#pragma once
#include "vice_news.hpp"
#include "vice_news_window.hpp"
namespace viceair {
// Only the game tick touches this. Carry a timed request to the next tick,
// where it can claim the same native table and mute as a random ad break.
struct BreakPolicy {
    NewsRotation recent{};
    NewsWindow window{};
    BreakSearch scan{};
    int pending=-1, source=-1;
    unsigned song=0;
    bool timed=false, news=false, blocked=false;
    void reset(){ *this={}; }
    void transport(std::uint64_t now){window.transport(now);pending=-1;}
    void request(int feed,int index,unsigned seq){pending=feed;source=index;song=seq;}
    bool claim(int feed,int index,unsigned seq){
        bool ok=feed>=0 && pending==feed && index==source && seq==song && !blocked;
        pending=-1;
        return ok;
    }
    bool accept(bool advert,unsigned id,unsigned long long now){
        if(advert && timed)return false;
        if(!advert && !recent.take(id,now))return false;
        news=!advert;
        return true;
    }
    static bool advance(bool timed,bool same,bool tuned){return !timed && same && tuned;}
    static bool right(bool focused,bool handset,bool paused){return focused && !handset && !paused;}
};
}
