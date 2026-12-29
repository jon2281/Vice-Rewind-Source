#include "tenet_reactions.hpp"
#include "tenet_media.hpp"
#include <cassert>
#include <cstdio>
using namespace vice_tenet;
const Key station{Route::web,0,1,2,3,99};
const Reading playing{station,65000};
using State=Reactions::Outcome;
int main(){
    Reactions cue;
    constexpr Clock t=100000;
    cue.begin(1,t,station,65000);
    assert(current_restore(1));
    confirm_restore(999);
    assert(cue.observe(t+200,playing)==State::none);
    assert(cue.observe(t+2500,playing)==State::timeout);
    assert(!current_restore(1) && !cue.take(t+9000,true));
    auto success=[&](unsigned id,Clock start){
        cue.begin(id,start,station,65000);
        confirm_restore(id);
        assert(cue.observe(start+650,playing)==State::confirmed);
        assert(!current_restore(id));
        assert(!cue.take(start+8649,true));
    };
    success(2,t+10000);
    assert(cue.take(t+18650,true)==1);
    assert(!cue.take(t+18700,true));
    success(3,t+20000);
    assert(!cue.take(t+28650,true)); // cooldown
    success(4,t+70000);
    assert(!cue.take(t+79000,false)); // talk or call
    assert(!cue.take(t+79100,true));
    success(5,t+80000);
    assert(cue.observe(t+82000,{})==State::none && !cue.take(t+89000,true)); // left car
    success(6,t+90000);
    assert(cue.observe(t+93000,{station,110000})==State::none && !cue.take(t+99000,true)); // manually jumped
    for(int n=0;n<4;n++){
        Clock now=t+100000+50000*n;
        success(7+n,now);
        assert(cue.observe(now+8640,{station,73500})==State::none);
        assert(cue.take(now+8660,true)==(n+1)%4+1);
    }
    cue.begin(20,t,station,65000);
    cue.begin(21,t+60,station,65000);
    confirm_restore(20);
    assert(cue.observe(t+650,playing)==State::none);
    cue.cancel();
    assert(!current_restore(21));
    // The same song can be scrubbed in the external app during a rewind.
    Timeline history;
    for(Clock ms=0;ms<20000;ms+=80)
        history.tick({0,1},t+ms,{station,int(60000+ms)});
    assert(history.available()>=15500);
    assert(history.tick({1,2,t+20000,t+20000},t+20000,{station,80000}).action==Action::start);
    auto d=history.tick({2,2,t+20000,t+25000,5000},t+25000,{station,98000});
    assert(d.action==Action::skip);
    fm::SpotifyState a;
    a.found=a.playing=a.desktop_app=a.tenet_web=true;
    a.target=1; a.title="test"; a.song_id=1;a.tenet_session=2; a.pos_s=65; a.len_s=125;
    a.tenet_sample_ms=t+16;
    assert(!fm::tenet_media::ready(a,t) && fm::tenet_media::ready(a,t+16));
    puts("Rewind feedback and DJ reaction safeguards passed");
}