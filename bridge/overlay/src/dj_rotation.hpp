// Vice Air R5.2: rotate compatible clip IDs, never store artist or playback metadata.
#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdint>
#include <random>
#include <string>
#include <vector>
#include <windows.h>
#include "nina_rotation.hpp"

namespace fm::dj {
struct Deck {
    std::vector<int> choices, order;
    size_t cursor = 0;
    void add(int n) { choices.push_back(n); }
    int draw(std::mt19937& rng, int prefer_from=0) {
        if(cursor==order.size()){
            const bool first=order.empty();
            const int last=first ? -1 : order.back();
            order=choices;
            std::shuffle(order.begin(),order.end(),rng);
            if(first && prefer_from>0){
                auto i=std::find_if(order.begin(),order.end(),[&](int n){return n>=prefer_from;});
                if(i!=order.end())std::iter_swap(i,order.begin());
            } else if(order.size()>1 && order.front()==last){
                std::swap(order.front(),order[std::uniform_int_distribution<size_t>(1,order.size()-1)(rng)]);
            }
            cursor=0;
        }
        return order.at(cursor++);
    }
};
struct Rotation {
    enum { Studio, Fennec, FennecAll, Returns, FennecReturns, Local };
    enum { NinaLinks=Local+30, NinaReturns, DeckCount };
    std::array<Deck,DeckCount> decks{};
    std::array<uint16_t,18> recent{};
    std::mt19937 rng;
    std::wstring path;
    bool extended=false, nina=false;
    int extras=0, returns=0;
    static bool exists(const std::wstring& s) {
        const auto attr=GetFileAttributesW(s.c_str());
        return attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY);
    }
    static bool marker(const std::wstring& name) {
        FILE* f=nullptr;
        if(_wfopen_s(&f,name.c_str(),L"rb") || !f)return false;
        char buf[8]{};
        bool ok=fread(buf,1,8,f)==8 && std::string_view(buf,8)=="VAAH5201";
        fclose(f);return ok;
    }
    void init(const std::wstring& dir,unsigned seed,bool desk){
        decks={};recent={};
        path=dir+L"\\vice-air-rotation-v1.bin";
        rng.seed(seed ^ unsigned(GetTickCount64()*2654435761u));
        extended=marker(dir+L"\\AfterHours\\bank.txt");
        // Guest recordings live separately from any imported original voice.
        extras=returns=0;
        if(fm::dj::nina::available(dir,0)){
            wchar_t name[64];
            for(;extras<110;++extras){
                swprintf_s(name,L"\\FennecLocal\\general-%03d.pcm",101+extras);
                if(extras<14 ? !fm::dj::nina::available(dir,extras) : !exists(dir+name))break;
            }
            for(;returns<12;++returns){
                swprintf_s(name,L"\\FennecLocal\\news-%03d.pcm",41+returns);
                if(returns<4 ? !fm::dj::nina::available(dir,fm::dj::nina::News+returns) : !exists(dir+name))break;
            }
        }
        for(int i=1;i<=80;++i)if(studio_random(i))decks[Studio].add(i);
        if(extended)for(int i=81;i<=190;++i)decks[Studio].add(i);
        // The included hosts need no legacy Fennec download. Distinct IDs
        // keep guest takes apart from the Studio and After Hours decks.
        nina=extras>=14 && returns>=4 &&
             fm::dj::nina::available(dir,fm::dj::nina::Night) &&
             fm::dj::nina::available(dir,fm::dj::nina::Heart+3);
        if(nina)for(int i=301;i<=314;++i)decks[Studio].add(i);
        for(int i=1;i<=100+extras;++i){
            if(plausible_joke(i))decks[Fennec].add(i);
            decks[FennecAll].add(i);
        }
        for(int i=1;i<=8;++i)decks[Returns].add(i);
        if(extended)for(int i=9;i<=20;++i)decks[Returns].add(i);
        if(desk)for(int i=21;i<=28;++i)decks[Returns].add(i);
        if(nina)for(int i=101;i<=104;++i)decks[Returns].add(i);
        for(int i=1;i<=40+returns;++i)decks[FennecReturns].add(i);
        for(int i=0;i<30;++i){
            auto& d=decks[Local+i];
            d.add(1001+i);
            if(extended){d.add(1031+i);d.add(1061+i);}
            if(desk)d.add(1091+i);
        }
        for(int i=301;i<=314;++i)decks[NinaLinks].add(i);
        for(int i=101;i<=104;++i)decks[NinaReturns].add(i);
        restore();
    }
    int nina_pick(bool after,int forced,bool event,bool favorite){
        if(!nina)return 0;
        if(forced>=1001 && forced<=1030)return pick(false,true,forced,true);
        if(after)return -decks[NinaReturns].draw(rng);
        if(favorite)return 2190; // a favourite must not consume a general link
        const auto key=uint16_t(512+forced);
        const bool context=event && fm::dj::nina::event(forced)>=0 &&
            std::find(recent.begin(),recent.end(),key)==recent.end();
        std::move(recent.begin()+1,recent.end(),recent.begin());
        recent.back()=context ? key : 0;
        return context ? forced : decks[NinaLinks].draw(rng);
    }
    int pick(bool after,bool studio,int forced,bool filter){
        if(forced>=1001 && forced<=1030)
            return decks[Local+forced-1001].draw(rng,extended?1031:0);
        if(forced<0 || forced>(studio?80:100))return 0;
        if(after)return -decks[studio?Returns:FennecReturns].draw(rng,studio?(nina?101:9):41);
        const auto key=uint16_t(forced+(studio?0:256));
        if(forced && std::find(recent.begin(),recent.end(),key)!=recent.end())forced=0;
        std::move(recent.begin()+1,recent.end(),recent.begin());
        recent.back()=forced ? key : 0;
        return forced ? forced : decks[studio?Studio:(filter?Fennec:FennecAll)].draw(rng,studio?(nina?301:81):101);
    }
    // Bounded, versioned data. Validate every stored permutation against the
    // IDs available today. Adding a pack resets only affected decks.
    using Words=std::vector<uint16_t>;
    static uint32_t checksum(const Words& w){
        uint32_t sum=2166136261u;
        for(auto x:w)sum=(sum^x)*16777619u;
        return sum;
    }
    void restore(){
        FILE* f=nullptr;
        if(_wfopen_s(&f,path.c_str(),L"rb") || !f)return;
        std::array<uint16_t,2048> raw{};
        const size_t bytes=fread(raw.data(),1,sizeof(raw),f);
        fclose(f);
        if(bytes<48 || bytes%2 || bytes>=sizeof(raw) || raw[0]!=0x5256 || raw[1]!=1)return;
        Words w(raw.begin(),raw.begin()+bytes/2-2);
        if(checksum(w)!=(uint32_t(raw[w.size()])|(uint32_t(raw[w.size()+1])<<16)))return;
        size_t offset=2+recent.size();
        auto restored=decks;
        for(auto& d:restored){
            if(&d==&restored[NinaLinks] && offset==w.size())break; // pre-host v1 file
            if(offset+2>w.size())return;
            const size_t count=w[offset++],pos=w[offset++];
            if(pos>count || offset+count>w.size())return;
            if(count && count==d.choices.size()){
                std::vector<int> ids(w.begin()+offset,w.begin()+offset+count);
                std::sort(ids.begin(),ids.end());
                if(ids==d.choices){
                    d.order.assign(w.begin()+offset,w.begin()+offset+count);
                    d.cursor=pos;
                }
            }
            offset+=count;
        }
        if(offset!=w.size())return;
        std::copy_n(w.begin()+2,recent.size(),recent.begin());
        decks=std::move(restored);
    }
    // Worker only. If the folder is read-only, the session still rotates.
    bool save() const {
        Words w{0x5256,1};
        w.insert(w.end(),recent.begin(),recent.end());
        for(auto& d:decks){
            w.push_back(uint16_t(d.order.size()));w.push_back(uint16_t(d.cursor));
            w.insert(w.end(),d.order.begin(),d.order.end());
        }
        auto sum=checksum(w);
        w.push_back(uint16_t(sum));w.push_back(uint16_t(sum>>16));
        const auto temp=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        FILE* f=nullptr;
        if(_wfopen_s(&f,temp.c_str(),L"wb") || !f)return false;
        bool ok=fwrite(w.data(),2,w.size(),f)==w.size();
        if(fclose(f)!=0)ok=false;
        if(ok && MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING))return true;
        DeleteFileW(temp.c_str());return false;
    }
};
}
