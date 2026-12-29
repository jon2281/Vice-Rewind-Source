#pragma once
#include "vice_surface.hpp"
#include "vice_handset_art.hpp"
#include "vice_phone.hpp"
#include <condition_variable>
#include <thread>
#include <array>

namespace vicephone {
// Only compose pixels off-thread. VISE handles and the render target never
// leave the script tick. Keep one pending view and one finished page at most.
struct Compositor {
    std::mutex guard;
    std::condition_variable wake;
    std::thread thread;
    View next;
    std::vector<uint8_t> completed;
    uint64_t session=0;
    bool waiting=false,done=false,failed=false;
    void run() noexcept {
        try{
            HandsetArt painter;
            std::vector<uint8_t> pixels;
            for(;;){
                std::unique_lock<std::mutex> lk(guard);
                wake.wait(lk,[&]{return waiting || done;});
                if(done)return;
                const auto seq=session;
                View v=std::move(next);waiting=false;
                lk.unlock();
                bool ok=painter.raster(v,pixels);
                lk.lock();
                if(seq==session && !waiting){
                    const auto expected=v.homeStrip?size_t(stripWidth)*stripHeight*4:690u*1206*4;
                    failed=!ok || pixels.size()!=expected;
                    if(!failed)completed.swap(pixels);
                }
            }
        } catch(...){std::lock_guard<std::mutex> l(guard);failed=true;done=true;}
    }
    void discard(){
        std::lock_guard<std::mutex> l(guard);
        ++session;waiting=false;next={};completed.clear();failed=false;
    }
    void stop(){
        {std::lock_guard<std::mutex> l(guard);done=true;}
        wake.notify_one();if(thread.joinable())thread.join();
    }
    ~Compositor(){stop();}
    void send(const View& v){
        if(!thread.joinable())thread=std::thread([this]{run();});
        {std::lock_guard<std::mutex> l(guard);++session;completed.clear();next=v;waiting=true;}
        wake.notify_one();
    }
    bool take(std::vector<uint8_t>& dst){
        std::lock_guard<std::mutex> l(guard);
        if(!completed.empty()){dst.clear();dst.swap(completed);}
        return !failed && !done;
    }
};
inline bool same_page(const View& a,const View& b){
    if(a.menu!=b.menu || a.library!=b.library || a.sunset!=b.sunset || a.note!=b.note || a.xbox!=b.xbox ||
       a.revision!=b.revision || a.total!=b.total || a.libraryReady!=b.libraryReady || a.youtube!=b.youtube)return false;
    if(a.library)return a.searching==b.searching && a.canReplay==b.canReplay && a.query==b.query &&
        a.cursor==b.cursor && a.index==b.index && a.confirmRemove==b.confirmRemove &&
        a.playlist==b.playlist && a.mix==b.mix && a.members==b.members;
    if(a.menu)return a.row==b.row && a.shuffle==b.shuffle && a.repeat==b.repeat && a.players==b.players &&
        a.playing==b.playing && a.title==b.title;
    return a.likeAvailable==b.likeAvailable && a.liking==b.liking && a.liked==b.liked &&
        a.playing==b.playing && a.youtube==b.youtube && a.xbox==b.xbox &&
        a.cover==b.cover && a.mode==b.mode && a.note==b.note && a.artist==b.artist &&
        a.title==b.title && a.player==b.player && std::floor(a.elapsed)==std::floor(b.elapsed) &&
        std::floor(a.duration)==std::floor(b.duration);
}
struct Handset {
    Surface surface;
    Compositor worker;
    View sent;
    bool requested=false,session=false;
    uint64_t sampled=0,again=0,back_until=0;
    struct Page {uint64_t key=0,last=0;uint32_t hash=0;};
    Page pages[3]{};
    int current=-1;
    std::vector<uint8_t> bytes;
    bool upload(Panel& p,uint64_t now){
        if(bytes.empty() || now<again)return true;
        if(bytes.size()!=690u*1206*4)return false; // a home strip must never become an app page
        static constexpr const char* names[]={"vice_air_p3_a","vice_air_p3_b","vice_air_p3_c"};
        const int use=(current+1)%3;
        auto& page=pages[use];
        if(page.key && now-page.last<550)return true;
        uint64_t key=0;
        auto status=p.api.picture_rgba(p.api.ctx,names[use],690,1206,bytes.data(),bytes.size(),&key);
        if(status==VISE_ERR_UNAVAILABLE){again=now+100;return true;}
        if(status!=VISE_OK || !key)return false;
        page.key=key;page.hash=vise::game::joaat32(names[use]);
        current=use;again=now+120;bytes.clear();return true;
    }
    void release(Panel& p){
        for(auto& page:pages){
            if(!page.key)continue;
            auto status=p.api.picture_release(p.api.ctx,page.key);
            if(status==VISE_OK || status==VISE_ERR_NOT_FOUND)page={};
        }
    }
    void shutdown(Panel& p){
        const vise::game::NativeInvoker inv(p.host);
        if(surface.id && p.host)surface.retire(inv,GetTickCount64());
        worker.stop();
        if(!surface.id)release(p); // VISE retires in-flight resources on game shutdown
    }
    template<class Log>
    void tick(Panel& p,const vise::game::NativeInvoker& inv,Handle ped,uint64_t now,Log log){
        if(!p.opened && !session && !surface.id && !pages[0].key && !pages[1].key && !pages[2].key &&
           now>=back_until)return;
        if(p.opened && !session){
            session=true;requested=false;sampled=0;again=0;current=-1;
        }
        const char* error=nullptr;
        if(p.opened){
            Surface::shield(inv);
            try{
                auto changed=p.updated.load();
                if(changed && changed!=sampled && !p.paused_since){
                    sampled=changed;
                    if(!requested || !same_page(sent,p.view)){
                        worker.send(p.view);sent=p.view;requested=true;
                    }
                }
                if(!worker.take(bytes))error="frame composition unavailable";
                if(!error && !surface.closing && !upload(p,now))error="handset texture unavailable";
                const bool confirmed=surface.confirmed,attached=surface.attached;
                const Page blank{};
                const auto& page=current>=0?pages[current]:blank;
                if(!error && !surface.step(inv,ped,true,now,page.key,page.hash))error=surface.reason;
                if(current>=0)pages[current].last=now;
                if(!attached && surface.attached)log("vice-phone: handset requested (690x1206), controls live");
                if(!confirmed && surface.confirmed)log("vice-phone: handset display confirmed (690x1206)");
            }catch(...){error="handset composition stopped";}
            if(error){p.close(error);log("vice-phone: closed (%s)",error);}
        }
        if(!p.opened){
            if(session){
                if(p.last_back && now>=p.last_back && now-p.last_back<150)back_until=now+180;
                session=false;worker.discard();sent={};bytes.clear();current=-1;
            }
            if(now<back_until)Surface::shield(inv);
            const bool had=surface.attached;
            surface.retire(inv,now);
            if(had && !surface.attached)log("vice-phone: handset released");
            if(!surface.id)release(p);
        }
    }
};
} // namespace vicephone
