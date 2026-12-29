#ifdef NDEBUG
#undef NDEBUG
#endif
#include "vice_handset.hpp"
#include "vice_home_strip.hpp"
#include <cassert>
#include "station_controls.hpp"
#include "vice_news_trace.hpp"
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstring>

namespace {
using Strip=vicebubble::Strip;
using namespace vicephone;
using Pixels=std::vector<uint8_t>;
using Frames=vicehome::LiveFrames;
// Model the game's stale-image failure: the visible image only changes
// after a newly resolved key. No close/reopen occurs in this test.
struct Sink {
    int uploads=0, releases=0, binds=0, refused=0, failures=0;
    uint64_t current=0, cache=0;
    bool direct=false;
    std::array<Pixels,4> pixels;
    Pixels display;
    static uint64_t VISE_CALL key(void*,const char* name){
        if(!std::strcmp(name,vicehome::artName))return 100;
        for(int i=0;i<3;++i)if(!std::strcmp(name,Frames::names[i]))return 101+i;
        return 0;
    }
    static vise_status_t VISE_CALL upload(void* ctx,const char* name,uint32_t width,uint32_t height,const uint8_t* bytes,size_t len,uint64_t* out){
        auto& sink=*static_cast<Sink*>(ctx);
        const auto id=key(ctx,name);
        assert(id>=100 && id<=103 && id!=sink.current);
        assert(width==stripWidth && height==stripHeight && len==Strip::size && bytes);
        sink.pixels[id-100].assign(bytes,bytes+len);++sink.uploads;
        if(id==100)sink.direct=true;
        *out=id;
        return VISE_OK;
    }
    static vise_status_t VISE_CALL bind(void* ctx,uint64_t asset,uint64_t picture){
        auto& s=*static_cast<Sink*>(ctx);
        assert(asset==100);
        if(picture){
            assert(!s.direct && picture>=101 && picture<=103 && !s.pixels[picture-100].empty());
            assert(s.current!=picture);
            if(s.refused>0){
                assert(s.current==s.cache);
                --s.refused;++s.failures;
                return VISE_ERR_UNAVAILABLE;
            }
            ++s.binds;
        }
        s.current=picture;
        return VISE_OK;
    }
    static vise_status_t VISE_CALL release(void* ctx,uint64_t id){
        auto& s=*static_cast<Sink*>(ctx);
        assert(id>=100 && id<=103 && id!=s.current && !s.pixels[id-100].empty());
        s.pixels[id-100].clear();
        ++s.releases;
        if(id==100)s.direct=false;
        return VISE_OK;
    }
    const Pixels& render(){
        const auto id=direct?100:current;
        if(id!=cache){
            assert(id && !pixels[id-100].empty());
            display=pixels[id-100];cache=id;
        }
        return display;
    }
};
auto cover(int n){
    auto art=std::make_shared<fm::CoverImage>();art->w=art->h=90;
    for(int i=0;i<8100;i++)art->rgba.insert(art->rgba.end(),
        {uint8_t(n*37+30),uint8_t(220-n*26),uint8_t(10+n*55),uint8_t(255)});
    return art;
}
int delta(const Pixels& a,const Pixels& b,int start,int end){
    assert(a.size()==Strip::size && b.size()==Strip::size);
    int count=0;
    for(int y=0;y<stripHeight;y++)for(int x=start;x<end;x++)
        count+=std::memcmp(&a[(y*stripWidth+x)*4],&b[(y*stripWidth+x)*4],4)!=0;
    return count;
}
}
void newsAndCard(){
    using Trace=viceair::NewsTrace;
    using R=Trace::Reason;
    Trace news;
    assert(!news.explain(1000,0,1,R::off));
    assert(news.explain(1000,0,1,R::waiting));
    assert(!news.explain(5000,0,1,R::waiting));
    assert(news.explain(5001,0,1,R::interface_busy));
    assert(!news.explain(5002,0,1,R::audio));
    assert(news.explain(5003,0,1,R::tail));
    assert(!news.explain(5004,0,1,R::tail));
    assert(news.explain(7000,0,2,R::waiting));
    assert(!news.explain(7001,0,2,R::off));
    assert(news.explain(7002,0,2,R::transport));
    for(int mode:{1,2}){
        fm::StationControls c;
        fm::NowPlayingCard card;
        auto step=[&](unsigned seq,uint64_t at,const char* title,bool prompt=false){
            return card.tick(c,{at,seq,true,true,mode,4},[&]{return fm::CardSong{title,"",prompt};});
        };
        card.skipped(-1,900);
        assert(step(1,1000,"First") && card.title=="First");
        card.skipped(-1,1700);
        assert(!step(2,1800,"Open player",true) && !card.card_ms && card.skip_ms==1700);
        assert(!step(3,1950,"") && card.skip_ms==1700);
        assert(step(4,2060,"Second") && !card.skip_ms && card.card_seq==4 && card.title=="Second");
        assert(!step(5,2100,"Open player",true) && !card.card_ms && card.skip_ms);
        assert(step(6,2420,"Third") && card.title=="Third");
        assert(!step(7,2500,"Open player",true) && !card.card_ms);
        assert(!step(7,28000,"Open player",true) && !card.skip_ms);
    }
}
int main(){
    newsAndCard();
    Sink sink;
    vise_gameui_api_v1 ui{};ui.size=sizeof ui;ui.ctx=&sink;ui.picture_rgba=Sink::upload;ui.picture_release=Sink::release;
    ui.picture_bind=Sink::bind;
    Compositor worker;Strip strip;
    assert(strip.frames.configure(ui,Sink::key,vicehome::artName));
    uint64_t t=1000;
    assert(strip.clear(ui,t) && strip.id && sink.uploads==1);
    auto show=[&](const char* title,auto art){
        for(int i=0;i<300;i++){
            t+=17;
            auto result=strip.compose(ui,worker,title,"buttons",true,t,art);
            assert(result!=Strip::Result::unavailable);
            if(result==Strip::Result::ready){
                assert(strip.id && strip.visible && strip.prepared && !strip.busy);
                assert(strip.caption==title && strip.art==art);
                return sink.render();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        assert(false);return Pixels{};
    };
    auto a=cover(0),b=cover(1),c=cover(2),d=cover(3);
    auto first=show("Ocean After Dark",a);
    const int old=sink.uploads;
    for(int i=0;i<120;i++)assert(show("Ocean After Dark",a)==first);
    assert(sink.uploads==old);
    auto second=show("Morning Signal",b);
    auto artOnly=show("Morning Signal",c);
    auto titleOnly=show("Return Trip",c);
    auto diff=[](const char* name,const Pixels& from,const Pixels& to,bool expectArt,bool expectTitle){
        int art=delta(from,to,0,75),title=delta(from,to,75,529),buttons=delta(from,to,529,stripWidth);
        std::printf("%s | art %d title %d controls %d changed pixels\n",name,art,title,buttons);
        assert((art>0)==expectArt && (title>0)==expectTitle && buttons==0);
    };
    diff("next",first,second,true,true);
    diff("late cover",second,artOnly,true,false);
    diff("title only",artOnly,titleOnly,false,true);
    const auto prior=sink.uploads;
    t+=400;
    // A superseded frame may be waiting in the worker, but must never replace the final one.
    for(unsigned i=0;i<12;i++)
        assert(strip.compose(ui,worker,"Pending "+std::to_string(i),"buttons",true,++t,d)==Strip::Result::waiting);
    auto final=show("Ocean After Dark",a);
    assert(sink.uploads==prior+1 && final==first && sink.releases==0);
    assert(sink.uploads==sink.binds && sink.binds==6);
    // Holding an alias for a short time must not publish partial or stale pixels.
    sink.refused=2;
    auto retry=show("Morning Signal",b);
    assert(retry==second && sink.failures==2 && strip.routed && !strip.failures);
    auto icon=show("Morning Signal",decltype(b){});
    assert(icon!=second && sink.render()==icon);
    t+=1000;strip.suspend(ui,worker,t);
    assert(!strip.visible && sink.render()==Pixels(Strip::size,0));
    assert(show("Ocean After Dark",a)==first);
    // Allow transient failures to recover. Fall back to the old direct
    // publication path only after three consecutive unavailable results.
    sink.refused=3;
    assert(show("Morning Signal",b)==second);
    assert(sink.direct && !strip.routed && !sink.current && sink.failures==5);
    assert(strip.id==100 && strip.frames.fallback);
    strip.stop(ui,worker);worker.stop();
    assert(sink.releases==4 && !sink.direct && sink.current==0);
    for(const auto& p:sink.pixels)assert(p.empty());
    std::puts("PASS continuous simulated home, late cover, rapid skips, idle, unchanged buttons, retries and fallback, HUD and news trace");
}
