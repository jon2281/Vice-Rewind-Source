#include "../src/vice_breaks.hpp"
#include "../src/windows_dj.hpp"
#include <cassert>
#include <limits>
#include <cstdio>

int main(){
    using namespace viceair;
    using Slot=NewsWindow::Slot;
    using namespace fm::dj;
    BreakPolicy b;
    auto& gate=b.window;
    assert(gate.slot(0,1,0,0,false)==Slot::change);
    assert(gate.slot(1,1,0,110,false)==Slot::defer);
    assert(gate.slot(5,1,43,110,false)==Slot::defer);
    assert(gate.slot(800,1,109,110,false)==Slot::tail);
    assert(gate.slot(850,1,109,110,true)==Slot::defer);
    assert(gate.slot(870,1,109.96,110,false)==Slot::defer);
    assert(gate.slot(900,1,0,0,false)==Slot::defer);
    assert(gate.slot(905,1,std::numeric_limits<double>::quiet_NaN(),110,false)==Slot::defer);
    assert(gate.slot(910,1,0,110,false)==Slot::defer);
    b.request(1,2,3);
    b.transport(910);
    assert(!b.claim(1,2,3));
    assert(gate.slot(950,1,109,110,false)==Slot::defer);
    b.transport(4500);
    assert(gate.slot(12499,1,109,110,false)==Slot::defer);
    assert(gate.slot(12500,1,109,110,false)==Slot::tail);
    assert(gate.miss(13000)==60);
    assert(!gate.allowed(72999) && gate.allowed(73000));
    assert(gate.miss(74000)==120);
    assert(gate.miss(200000)==240 && gate.miss(500000)==480 && gate.miss(1100000)==480);
    gate.found();assert(gate.allowed(1100001));
    assert(gate.slot(1100010,2,0,0,false)==Slot::change);

    Schedule schedule{};
    for(int i=0;i<241;++i)assert(schedule.tick(1,"A",.25,true,0,10)==Break::none);
    assert(schedule.tick(1,"A",.25,false,1,10,true)==Break::none);
    assert(schedule.tick(1,"A",.25,true,1,10,true)==Break::bulletin);
    assert(schedule.tick(1,"A",.25,true,1,10,true)==Break::none);
    assert(schedule.tick(1,"B",.25,true,0,10)==Break::none);
    for(int i=0;i<241;++i)assert(schedule.tick(1,"B",.25,true,0,10)==Break::none);
    // Skip with overdue news. Nina may speak but the song cannot be stopped.
    assert(schedule.tick(1,"C",.25,true,0,10)==Break::line);
    assert(schedule.listening>=60.);
    for(int i=0;i<42;++i)assert(schedule.tick(1,"C",.25,true,0,10)==Break::none);
    assert(schedule.tick(1,"C",.25,true,1,10,true)==Break::bulletin);
    Schedule stream{};
    for(int i=0;i<241;++i)assert(stream.tick(1,"A",.25,true,1,10)==Break::none);
    assert(stream.tick(1,"B",.25,true,1,10)==Break::bulletin);

    auto& s=b.scan;
    s.start(88);
    assert(!s.examine(88,60));
    assert(!s.examine(89,0));
    assert(s.examine(89,60) && !s.examine(89,60) && s.changed==1);
    assert(!s.examine(90,140) && s.wrongLength==1);
    assert(!s.examine(91,12) && s.wrongLength==2);
    s.start(92);
    for(int n=0;n<14;++n){
        assert(s.maySkip(.12*n,0)); ++s.requests;
        assert(!s.examine(92,62));
    }
    assert(!s.changed && !s.done(1.60,.1) && !s.maySkip(1.60,.1));
    assert(s.examine(93,55)); // last response still considered
    assert(s.done(1.8,0) && !s.maySkip(1.8,0));
    s.start(0);assert(s.done(2.,.1) && !s.maySkip(2.,0));
    b.reset();assert(b.window.allowed(0) && !b.scan.changed);
    puts("PASS clocked and unclocked news, real tail, manual skip, last candidate, delayed duration, retry limits");
}