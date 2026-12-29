#include "tenet_timeline.hpp"
#include <cstdio>
#include <string_view>
using namespace vice_tenet;
#define CHECK(cond) do{if(!(cond)){std::fprintf(stderr,"Failure at %d: %s\n",__LINE__,#cond);return 1;}}while(false)

int main(){
    const Key key{Route::web,0,3,2,4,53};
    Timeline tl;
    // Only two seconds of fresh music before a 3.721 s rewind.
    for(int i=0;i<2000;i+=80)tl.tick({0,1},10000+i,{key,40000+i});
    CHECK(tl.tick({1,42,12000,12000},12000,{key,42000}).action==Action::start);
    const Signal finish{2,42,12000,15721,3721};
    auto skipped=tl.tick(finish,15721,{key,45721});
    CHECK(skipped.action==Action::skip && std::string_view(skipped.why)=="insufficient continuous history");
    for(int i=0;i<3;++i){
        tl.reset_playback();
        CHECK(tl.available()==0);
        CHECK(tl.tick(finish,260000+i*1000,{}).action==Action::quiet);
    }
    // A held finish must still allow the next song's history to accumulate.
    const Key next{Route::local,1,2,3,77,0};
    for(int i=0;i<4000;i+=80)
        CHECK(tl.tick(finish,263000+i,{next,60000+i}).action==Action::quiet);
    CHECK(tl.available()==3920);
    CHECK(tl.tick({1,43,267000,267000},267000,{next,64000}).action==Action::start);
    const Signal sought{2,43,267000,268000,1000};
    const auto d=tl.tick(sought,268000,{next,65000});
    CHECK(d.action==Action::seek && d.target==63000);
    tl.reset_playback();
    CHECK(tl.due(sought,268001));
    CHECK(tl.tick(sought,268001,{next,63000}).action==Action::quiet);
    CHECK(tl.tick(sought,268081,{next,63080}).action==Action::quiet && tl.available()==80);
    // An interrupted hold must not be eligible after a gate change.
    CHECK(tl.tick({1,44,268100,268100},268100,{next,63099}).action==Action::start);
    tl.reset_playback();
    const Signal orphan{2,44,268100,268300,200};
    const auto missed=tl.tick(orphan,268300,{next,63299});
    CHECK(missed.action==Action::skip && std::string_view(missed.why)=="no matching start");
    tl.reset_playback();
    CHECK(tl.tick(orphan,268500,{}).action==Action::quiet);
    tl={}; // Listener::close clears the completed edge, too.
    CHECK(tl.tick(orphan,268600,{}).action==Action::skip);
    std::puts("PASS latched skip/seek, gate transitions, next rewind, orphan and full close");
}
