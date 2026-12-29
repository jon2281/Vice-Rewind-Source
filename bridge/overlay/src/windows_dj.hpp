// Local Windows preview. Fennec concept and audio by the contributor of
// kunaiss/GTA-6-Custom-Radio-Station#80. No web services or song history.
#pragma once
#include <cstdint>
#include "local_bulletins.hpp"
#include "song_intro.hpp"
#include "dj_rotation.hpp"
#include <cmath>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <functional>
#include <windows.h>

namespace fm::dj {
inline std::atomic<float> music_energy{0.f};
constexpr unsigned rate = 48000;
constexpr size_t maximum = rate * 12;
enum class Break { none, line, bulletin, reaction };

// Script tick only. Keep a bounded, memory-only suppression history.
struct FavoriteGate {
    std::array<size_t,32> recent{};
    size_t cursor=0;
    uint64_t next=0;
    template<class Media,class Library>
    bool take(uint64_t now,bool web,const std::string& title,const std::string& artist,
              const Media& media,const Library& library){
        if(now<next || title.empty() || artist.empty() || title.size()>=255 || artist.size()>=255 ||
           title.find_first_not_of(" \r\n\t")==std::string::npos ||
           artist.find_first_not_of(" \r\n\t")==std::string::npos ||
           !media.playing || !media.found || media.target!=1 || media.desktop_app==web ||
           title!=media.title || artist!=media.artist || !library.has({web,title,artist}))return false;
        const std::hash<std::string> digest;
        // Cross-player repeats of the same recording also stay silent.
        const size_t key=(digest(title) ^ (digest(artist)*size_t(16777619))) | size_t(1);
        if(std::find(recent.begin(),recent.end(),key)!=recent.end())return false;
        recent[cursor]=key; cursor=(cursor+1)%recent.size();
        next=now+600000;
        return true;
    }
};

// One update per metadata change. Album art refreshes should never start a break.
struct Schedule {
    int station = -1;
    std::string previous;
    double listening = 0, settled = 0, cooldown = 0;
    bool reaction = false;
    // A dedicated host is audible even on a long first track. Do not talk
    // over pre-roll, dialogue, rewind, news or a series of cold-start skips.
    bool welcomed=false;
    double steady=0;
    int first_source=-1;
    std::string first_id;
    bool welcome(bool nina,int source,const std::string& id,double dt,bool safe,int spacing){
        if(welcomed)return false;
        if(!nina || !safe || id.empty() || cooldown>0 || reaction || source!=first_source || id!=first_id){
            steady=0;first_id=id;first_source=source;return false;
        }
        steady+=std::clamp(dt,0.,.25);
        if(steady<8.)return false;
        welcomed=true;cooldown=spacing;return true;
    }
    void leave() { steady=0;first_source=-1;first_id.clear();station = -1; previous.clear(); reaction = false; settled = 0; }
    Break tick(int source, const std::string& identity, double dt, bool safe, int interval, int spacing, bool atTail=false) {
        if (source < 0) { leave(); return Break::none; }
        if (source != station) { leave(); station = source; previous = identity; }
        dt = std::clamp(dt, 0., 0.25);
        listening += dt;
        settled += dt;
        cooldown = std::max(0., cooldown - dt);
        const bool changed = !previous.empty() && !identity.empty() && identity != previous;
        if (!identity.empty() && identity != previous) previous = identity;
        if (reaction) {
            reaction = false;
            if (safe) { cooldown = spacing; return Break::reaction; }
            return Break::none;
        }
        if (!safe || settled < 5.0 || cooldown > 0) return Break::none;
        if (atTail && !changed && !identity.empty() && interval>0 && listening>=60.*interval) {
            listening=0;
            cooldown=spacing;
            return Break::bulletin;
        }
        if (!changed) return Break::none;
        cooldown = spacing;
        if (!atTail && interval > 0 && listening >= 60.0 * interval) {
            listening = 0;
            return Break::bulletin;
        }
        return Break::line;
    }
};

// Decode offline. One worker reads only the requested 48 kHz mono clip.
// State transitions ensure disk access, allocations and waits stay out of the mixer.
class Host {
    enum Phase { idle, queued, loading, ready, mixing };
    std::atomic<Phase> phase{idle};
    std::atomic<bool> cancel{false};
    std::atomic<int> failure{0};
    std::thread loader;
    std::mutex lock;
    std::condition_variable changed;
    bool stop = false;
    std::wstring dir,song,artist;
    int request = 0;
    bool event_take = false;
    bool favorite_take = false;
    nina::Order takes;
    int loaded_take = 0;
    std::atomic<int> completed_take{0},take_started{0},take_ended{0};
    void commit_take() {
        if(const int code=completed_take.exchange(0)){
            try { takes.commit(code); } catch(...) {} // History failures must never stop playback.
        }
    }
    bool nina_clip(int slot) {
        loaded_take=takes.choose(slot,[&](int bank){return short_voice(nina::path(dir,slot,bank));});
        return loaded_take!=0;
    }
    int loaded_tag = 0; // Published by the loader when phase becomes ready.
    bool audition = false;
    std::atomic<int> started{0}, finished{0}, next_preview{0};
    // Take only the request written by DJ Nina Setup. Validate and remove it
    // through the same exclusive handle. Never follow a reparse point.
    bool take_preview() {
        const auto file=dir+L"\\NinaAfterDark.once";
        HANDLE h=CreateFileW(file.c_str(),GENERIC_READ|DELETE,0,nullptr,OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        BY_HANDLE_FILE_INFORMATION info{};
        char buf[9]{}; DWORD n=0;
        FILE_DISPOSITION_INFO remove{TRUE};
        const bool valid=GetFileInformationByHandle(h,&info) && info.nNumberOfLinks==1 &&
            !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
            ReadFile(h,buf,sizeof(buf),&n,nullptr) && n==8 && std::string_view(buf,n)=="NINA4-V1" &&
            SetFileInformationByHandle(h,FileDispositionInfo,&remove,sizeof(remove));
        CloseHandle(h);
        return valid;
    }
    bool load_preview(int tag) {
        static constexpr const wchar_t* paths[]={
            L"\\NinaFavorites\\general-004.pcm",L"\\FennecLocal\\general-114.pcm",
            L"\\NinaEvents\\general-001.pcm",L"\\NinaEvents\\night-027.pcm"};
        return tag>=1 && tag<=4 && short_voice(dir+paths[tag-1]);
    }
    Rotation rotation;
    std::atomic<float> requested_level{.70f};
    float level=.70f;
    int voice_id=1;
    bool original=false;
    std::vector<int16_t> clip;
    size_t pos = 0;
    float amount = 0.f;
    // 30 alternate local reads followed by 8 returns for each studio host.
    // All clips are rendered before distribution. Only the voice worker reads PCM.
    std::wstring news_bank;
    bool expanded=false;
    bool extra_clip(int n) {
        if(n<0 || n>=46)return false;
        FILE* f=nullptr;
        if(_wfopen_s(&f,news_bank.c_str(),L"rb") || !f)return false;
        uint32_t header[48]{};
        const bool valid=fread(header,sizeof(uint32_t),48,f)==48 && header[0]==0x324E4156u;
        const auto from=header[1+n],to=header[2+n];
        bool ok=valid && from>=sizeof(header) && to>from && to<=sizeof(header)+46*maximum*2 &&
                !(from%2 || to%2) && to-from>=4800 && to-from<=maximum*2 && !fseek(f,long(from),SEEK_SET);
        if(ok){
            clip.resize((to-from)/2);
            ok=fread(clip.data(),2,clip.size(),f)==clip.size();
        }
        fclose(f);return ok;
    }

    bool load(int id,int voice) {
        if(const int slot=nina::guest(id,voice);slot>=0){
            if(nina_clip(slot)){
                if(slot==13 && nina::bank_of(loaded_take)==nina::Original)loaded_tag=2;
                return true;
            }
            if(voice==3)return false;
            return load(id<0 ? (voice ? -1 : -1-((-id-1)%8)) : (voice ? 2 : 3),voice);
        }
        if(voice==3 && (id<1001 || id>1120))return false;
        // News Desk IDs occupy separate slots, even if the optional bank is installed later.
        if(id>=1091 && id<=1120) {
            if(expanded && extra_clip(id-1091))return true;
            id-=90;
        } else if(voice && id<=-21 && id>=-28){
            if(expanded && extra_clip(30+(voice==2?8:0)+(-id-21)))return true;
            id+=20;
        }
        const bool local=id>=1001;
        const bool add=local ? id>1030 : voice ? (id>80 || id< -8) : (id>100 || id< -40);
        const std::wstring root=dir+(add?L"\\AfterHours":L"");
        const auto bank=local ? root : voice==0 ? dir+(add?L"\\FennecLocal":L"\\..\\dj") :
                        root+(voice==2 ? L"\\female" : L"\\male");
        wchar_t name[40];
        if(local)swprintf_s(name,L"\\local\\local-%03d.pcm",id-1000);
        else swprintf_s(name,L"\\%s-%03d.pcm", id<0 ? L"news" : L"general", id<0 ? -id : id);
        if(read_pcm(bank+name)){
            if(!voice && id==114)loaded_tag=2;
            return true;
        }
        // The extension may have been removed since startup.
        if(!add)return false;
        const int fallback=local ? 1001+(id-1001)%30 : id<0 ? -1-((-id-1)%8) : (voice ? 2 : 3);
        return load(fallback,voice);
    }
    bool read_pcm(const std::wstring& file) {
        FILE* fp = nullptr;
        if (_wfopen_s(&fp,file.c_str(),L"rb") || !fp) return false;
        const bool seek = fseek(fp,0,SEEK_END)==0;
        const long bytes = seek ? ftell(fp) : 0;
        bool good = bytes >= 4800 && bytes <= long(maximum*2) && (bytes%2)==0;
        if (good) {
            rewind(fp);
            clip.resize(bytes/2);
            good = fread(clip.data(),1,bytes,fp)==size_t(bytes);
        }
        fclose(fp);
        return good;
    }
    // Worker only. These IDs are reserved by LocalDesk and excluded from
    // the random Fennec deck. No impact on speech timing or saved rotation.
    bool event_clip(int id) {
        const int slot=nina::event(id);
        if(slot<0)return false;
        const bool night=id==27 && takes.night_first();
        if(!nina_clip(night?nina::Night:slot) && (id!=27 || !nina_clip(night?slot:nina::Night)))return false;
        if(nina::bank_of(loaded_take)==nina::Original){
            if(nina::slot_of(loaded_take)==nina::Night)loaded_tag=4;
            if(id==1)loaded_tag=3;
        }
        return true;
    }
    bool short_voice(const std::wstring& file){
        if(!read_pcm(file))return false;
        // Headerless PCM cannot identify its sample rate. Exclude common
        // mistaken containers and silent or constant files before mixing.
        const std::string_view head(reinterpret_cast<const char*>(clip.data()),4);
        if(head=="RIFF" || head=="RIFX" || head=="RF64" || head=="OggS" ||
           head=="fLaC" || head=="FORM" || head.substr(0,3)=="ID3")return false;
        const auto range=std::minmax_element(clip.begin(),clip.end());
        return int(*range.second)-int(*range.first)>=32;
    }
    bool favorite_clip(){
        // Sparse folder, independent of news, event and general numbering.
        // A single available clip sits out the following opportunity.
        const int previous_favorite=takes.previous_favorite();
        for(int i=0;i<4;++i){
            const int slot=((previous_favorite ? previous_favorite : 3)+i)%4+1;
            if(slot==previous_favorite)continue;
            if(nina_clip(nina::Heart+slot-1)){
                if(slot==4 && nina::bank_of(loaded_take)==nina::Original)loaded_tag=1;
                return true;
            }
        }
        takes.sit_out();
        return false;
    }
    void work() {
        for (;;) {
            std::unique_lock<std::mutex> guard(lock);
            changed.wait(guard,[this]{return stop || phase.load()==queued;});
            if (stop) return;
            const int id=request,voice=voice_id;
            const bool event=event_take;
            const bool favorite=favorite_take;
            phase=loading;
            guard.unlock();
            commit_take();
            bool ok = false;
            loaded_take=0;
            loaded_tag=0;
            audition=id>=2101 && id<=2104;
            const bool rewind_line=id>=2201 && id<=2204;
            if(rewind_line){
                try {
                    ok=nina_clip(nina::Rewind+id-2201);
                    if(ok)loaded_tag=id;
                }catch(...){}
            }else if(audition){
                try {ok=load_preview(id-2100);} catch (...) {}
                if(ok)loaded_tag=id-2100;
                else next_preview=id==2104 ? 0 : id-2099;
            }else{
                if(event)try {ok=event_clip(voice==3 || !voice ? id : studio_event(id));} catch (...) {}
                if(favorite)try {ok=favorite_clip();} catch (...) {}
                if(!ok && voice==3 && (event || favorite))try{ok=load(rotation.nina_pick(false,0,false,false),3);}catch(...){}
                if(!ok)try { ok=id==2000 ? render_song(song,artist,clip) : load(id,voice); } catch (...) {}
            }
            if (!ok) failure=id;
            if(ok && !rewind_line && !audition && id!=2000 && !cancel.load()){
                try { rotation.save(); } catch (...) {} // never sacrifice audio for history
            }
            pos=0;
            amount=0;
            phase = ok && !cancel.load() ? ready : idle;
        }
    }
public:
    bool start(const std::wstring& directory,int percent,unsigned seed) {
        if (loader.joinable()) return false;
        dir=directory; stop=false;
        news_bank=dir+L"\\..\\..\\..\\scripts\\vice-air\\ViceAirNews.bank";
        FILE* pack=nullptr;uint32_t magic=0;
        expanded=!_wfopen_s(&pack,news_bank.c_str(),L"rb") && pack &&
                 fread(&magic,4,1,pack)==1 && magic==0x324E4156u;
        if(pack)fclose(pack);
        try { rotation.init(dir,seed,expanded); takes.init(dir); } catch(...) {return false;}
        cancel=false;
        set_level(percent);
        FILE* legacy=nullptr;
        original=(!_wfopen_s(&legacy,(dir+L"\\..\\dj\\general-001.pcm").c_str(),L"rb") && legacy);
        if(legacy)fclose(legacy);
        completed_take=0; take_started=0; take_ended=0;
        started=0; finished=0; next_preview=0; failure=0;
        try {loader=std::thread(&Host::work,this);} catch (...) {return false;}
        if(original && take_preview())next_preview=1;
        return true;
    }
    void close() {
        if (!loader.joinable()) return;
        {std::lock_guard<std::mutex> guard(lock); stop=true;}
        changed.notify_one();
        loader.join();
        commit_take();
        next_preview=0;
        phase=idle;
    }
    bool has_extension() const {return rotation.extended;}
    int extra_lines() const {return rotation.extras;}
    int extra_returns() const {return rotation.returns;}
    bool studio_guest() const {return rotation.nina;}
    static int studio_event(int id){
        switch(id){
            case 45: case 46: case 47: return 98;
            case 80: return 70;
            case 79: return 36;
            case 73: case 74: return 1;
            case 27: return 27;
            default: return 0;
        }
    }
    bool busy() const {return phase.load()!=idle;}
    int error() {return failure.exchange(0);}
    int started_clip() {return started.exchange(0);}
    int finished_clip() {return finished.exchange(0);}
    int started_take() {return take_started.exchange(0);}
    int finished_take() {return take_ended.exchange(0);}
    bool preview_pending() const {return next_preview.load()!=0;}
    bool rewind_line(int slot) {
        if(slot<1 || slot>4 || !loader.joinable() || busy() || requested_level.load()<=0.f)return false;
        std::lock_guard<std::mutex> guard(lock);
        request=2200+slot; voice_id=0; event_take=favorite_take=false;
        cancel=false; phase=queued; changed.notify_one();return true;
    }
    bool preview() {
        if(!loader.joinable() || busy() || requested_level.load()<=0.f)return false;
        const int tag=next_preview.load();
        if(!tag)return false;
        std::lock_guard<std::mutex> guard(lock);
        voice_id=0; request=2100+tag; event_take=favorite_take=false;
        cancel=false; phase=queued; changed.notify_one();
        return true;
    }
    void set_level(int percent) {requested_level.store(std::clamp(percent,0,100)*.01f);}
    int voice(int preference) const {return preference==3 && rotation.nina ? 3 : preference==0 && original ? 0 : preference==2 ? 2 : 1;}
    int speak(bool after,int preference=1,int forced=0,bool filter=true,bool local_event=false,bool favorite=false) {
        if(!loader.joinable() || busy() || requested_level.load()<=0.f) return 0;
        std::lock_guard<std::mutex> guard(lock);
        voice_id=voice(preference);
        const int id=voice_id==3 ?
            rotation.nina_pick(after,forced,local_event && filter,favorite && !local_event && !after && !forced && filter) :
            rotation.pick(after,voice_id!=0,forced,filter);
        if(!id)return 0;
        request=id;
        // Suppressed requests become generic draws. Never override such draws.
        event_take=local_event && filter && !after && forced>0 && forced==id &&
                   (voice_id==3 ? nina::event(id)>=0 : voice_id==0 ? !plausible_joke(id) : rotation.nina && studio_event(id)!=0);
        favorite_take=favorite && !local_event && !after && !forced && filter && (voice_id==0 || rotation.nina);
        cancel=false;
        phase=queued;
        changed.notify_one();
        return id;
    }
    bool intro(std::wstring title,std::wstring by) {
        if (!loader.joinable() || busy() || title.empty() || title.size()>55 || by.size()>48)return false;
        std::lock_guard<std::mutex> guard(lock);
        song=std::move(title); artist=std::move(by); request=2000; event_take=favorite_take=false;
        cancel=false;phase=queued;changed.notify_one();return true;
    }
    void silence() { cancel=true; }
    // Only the ring writer touches the following two methods, under g_ring_mu.
    bool begin_block() {
        level=requested_level.load(std::memory_order_relaxed);
        const auto state=phase.load();
        if (state==ready) {
            if (cancel) {phase=idle;return false;}
            if(loaded_tag)started.store(loaded_tag);
            if(loaded_take)take_started.store(loaded_take);
            phase=mixing;
            return true;
        }
        if (state!=mixing) return false;
        if (cancel && amount==0.f) {
            if(loaded_tag)finished.store(-loaded_tag);
            if(loaded_take)take_ended.store(-loaded_take);
            phase=idle;return false;
        }
        return true;
    }
    bool mix(float* stereo, float gain) {
        // Preserve spatialization, speech attenuation and the existing peak limiter.
        // Duck over 90 ms. Restore over the last 250 ms. Abort in 25 ms.
        const bool abort=cancel.load(std::memory_order_relaxed);
        const size_t left=clip.size()-pos;
        amount=abort ? std::max(0.f,amount-1.f/1200) :
            std::min({1.f,amount+1.f/4320,float(left-1)/12000.f});
        const float voice=float(clip[pos++]) * (1.f/32768) * gain * level *
                          std::min(1.f,amount*5.f);
        const float bed=1.f-0.78f*amount;
        stereo[0]=stereo[0]*bed+voice;
        stereo[1]=stereo[1]*bed+voice;
        if (pos==clip.size() || (abort && amount<=0.f)) {
            // An interrupted audition gets another chance at the next safe break.
            if(audition && !abort)next_preview=loaded_tag==4 ? 0 : loaded_tag+1;
            if(loaded_tag)finished.store(abort ? -loaded_tag : loaded_tag);
            if(loaded_take){
                if(!abort)completed_take.store(loaded_take);
                take_ended.store(abort ? -loaded_take : loaded_take);
            }
            phase=idle;return false;
        }
        return true;
    }
};
inline Host host;
} // namespace fm::dj
