// Offline tests. No controller or game required.
#include "dualsense.h"
#include "input_hints.h"
#include "recovery.h"
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>
using namespace vice_ds;
int main(){
    assert(supported(0x054c,0x0ce6,1,5) && supported(0x054c,0x0df2,1,5));
    assert(!supported(0x045e,0x0ce6,1,5) && !supported(0x054c,0x0ce6,1,6));
    assert(!supported(0x054c,0x09cc,1,5) && !supported(0x054c,0x0ce6,12,5));
    unsigned char data[78]{};
    assert(!decode(nullptr,64).valid && !decode(data,0).valid);
    assert(!decode(data,64).valid);
    for (const auto sample:{0u,Left,Right,Both}){
        for (unsigned extra=0;extra<256;extra+=4){
            const auto val=static_cast<unsigned char>(sample|extra);
            memset(data,0xff,sizeof data);
            data[0]=1; data[9]=val;
            assert(decode(data,64).valid && decode(data,64).bits==sample);
            assert(!decode(data,63).valid);
            data[6]=val;
            assert(decode(data,10).valid && decode(data,10).bits==sample);
            assert(decode(data,78).valid && decode(data,78).bits==sample);
            assert(!decode(data,9).valid);
            data[0]=0x31; data[10]=val;
            assert(decode(data,78).valid && decode(data,78).bits==sample);
            assert(!decode(data,64).valid);
        }
    }
    std::puts("PASS DualSense and Edge filter, 1024 report cases and malformed input");
    Recent recent;
    assert(!recent.read(10).valid);
    recent.push({true,Both},1000);
    assert(recent.read(1050).valid && !recent.read(1051).valid && !recent.read(999).valid);
    assert(!recent.read(1100).valid);
    vice_recovery::ShoulderHold stale;
    for (Tick t=1000;t<=1200;t+=5)
        assert(stale.update(recent.read(t).bits==Both,.005)<.1);
    Chord c;
    const auto step=[&](unsigned bits,Tick t,bool ok=true){
        return c.step({true,bits},ok,t,250);
    };
    for (unsigned b:{Left,Right}){
        c={};
        assert(!step(Both,100).pair);  // connected while held
        assert(!step(0,101).mask);
        assert(!step(b,110).mask);
        assert(!step(Both,361).mask);  // normal wheel followed by page button
        assert(!step(Both,830).pair);
        assert(!step(0,900).mask);
        assert(!step(b,1000).mask);
        auto q=step(Both,1250);
        assert(q.started && q.pair && q.mask && q.leadMs==250);
        q=step(Both,2500);
        assert(!q.started && q.mask && q.pair);
        q=step(b,2510);
        assert(!q.pair && q.mask);
        assert(!step(Both,2520).pair);
        assert(step(0,2530).mask && !step(0,2540).mask);
        assert(step(Both,2550).started);
        assert(!step(Both,2560,false).mask);  // foreground / phone / pause
        assert(!step(Both,2960).pair);
        assert(!step(0,2970).mask && step(Both,2980).pair);
        assert(!c.step({},true,2990,250).pair);  // unplug
        assert(!step(Both,3100).pair && !step(0,3110).mask);
        assert(step(Both,3120).pair);
        assert(!step(Both,1550).pair);
    }
    for (Tick delta=0;delta<1000;++delta) {
        for (unsigned side:{Left,Right}) {
            c={};
            step(0,10);
            assert(!step(side,20).mask);
            auto req=step(Both,20+delta);
            assert(req.pair==(delta<=250) && req.started==req.pair && req.mask==req.pair);
            assert(!step(side,1060).pair && !step(Both,1070).pair);
            step(0,1080);
            assert(step(Both,1090).started);
        }
    }
    std::puts("PASS 2000 pair timings, L1 alone, R1 alone, paging, partial release, neutral re-arm, unplug and focus");
    for (unsigned hz:{24u,30u,60u,90u,120u,144u,240u}) {
        for (bool fast:{false,true}) {
            c={}; step(0,1);
            vice_recovery::ShoulderHold h;
            const double limit=vice_recovery::holdThreshold(fast,fast,.3);
            bool accepted=false;
            for (unsigned i=0;i<hz;++i) {
                auto req=step(Both,100+i*1000/hz);
                const double elapsed=h.update(req.pair,1./hz);
                if (elapsed>=limit) {
                    const double actual=double(i)/hz;
                    assert(actual+.000001>=limit && actual<=limit+1./hz+.000001);
                    accepted=true;break;
                }
            }
            assert(accepted);
            assert(!h.update(step(Left,1100).pair,1./hz));
        }
    }
    using namespace vice_input;
    assert(std::strstr(boundary(false,true),"L1 + R1"));
    assert(std::strstr(injury(false,true),"L1 + R1"));
    assert(std::strstr(injury(false,false),"LB + RB"));
    assert(std::strstr(boundary(true,true),"Backtick"));
    std::puts("PASS normal and low-health holds at 24-240 FPS, PS5 / Xbox / keyboard hints");
}
