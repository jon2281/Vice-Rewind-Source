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
    assert(identify(0x054c,0x09cc,1,5)==Pad::ds4 && identify(0x054c,0x05c4,1,5)==Pad::ds4);
    assert(identify(0x054c,0x0ba0,1,5)==Pad::adapter);
    assert(identify(0x054c,0x0ce6,1,5)==Pad::ds5 && identify(0x054c,0x0df2,1,5)==Pad::ds5);
    for (const unsigned pid:{0x05c4u,0x09ccu,0x0ba0u,0x0ce6u,0x0df2u}) {
        assert(!supported(0x045e,pid,1,5) && !supported(0x054c,pid,1,6));
        assert(!supported(0x054c,pid,12,5) && !supported(0x054c,pid,1,4));
    }
    assert(!supported(0x054c,0x9999,1,5));
    unsigned char data[80]{};
    for (auto p:{Pad::ds4,Pad::adapter,Pad::ds5,Pad::none}) {
        assert(!decode(p,nullptr,64).valid);
        for(unsigned n=0;n<=sizeof data;++n) {
            for(unsigned id=0;id<256;++id) {
                data[0]=static_cast<unsigned char>(id);
                data[1]=0x80;
                bool usb=n==64 && id==1;
                bool compact=(n==10 || n==78) && id==1;
                bool extended=n==78 && ((p==Pad::ds4 && id==0x11) || (p==Pad::ds5 && id==0x31));
                const bool ok=(p==Pad::adapter) ? usb : p!=Pad::none && (usb || compact || extended);
                assert(decode(p,data,n).valid==ok);
            }
        }
    }
    std::puts("PASS Sony identity, gamepad collections, null and 82944 report ID/length combinations");
    for(unsigned byte=0;byte<256;++byte) {
        const auto val=static_cast<unsigned char>(byte);
        const auto opposite=static_cast<unsigned char>(val^Both);
        for(auto p:{Pad::ds4,Pad::ds5,Pad::adapter}) {
            const auto check=[&](unsigned n) {
                const auto sample=decode(p,data,n);
                assert(sample.valid && sample.pad==p && sample.bits==(val&Both));
            };
            memset(data,0xff,sizeof data);
            data[0]=1; data[31]=0;
            data[6]=isPS4(p)?val:opposite;
            data[9]=isPS4(p)?opposite:val;
            check(64);
            if (p==Pad::adapter) {
                data[31]=4;
                assert(!decode(p,data,64).valid);
                continue;
            }
            data[6]=val;
            check(10); check(78);
            data[0]=isPS4(p)?0x11:0x31;
            data[8]=isPS4(p)?val:opposite;
            data[10]=isPS4(p)?opposite:val;
            check(78);
            if (p==Pad::ds4) {
                data[1]=0;
                assert(!decode(p,data,78).valid);
            }
        }
    }
    std::puts("PASS 2304 button layouts, opposing trigger values, idle dongle and invalid Bluetooth header");
    {
        Selection select;
        Samples s{};
        auto sample=[&](unsigned a,unsigned b) {
            s[0]={true,a,Pad::ds5}; s[1]={true,b,Pad::ds4};
            return select.pick(s);
        };
        assert(sample(0,Both).bits==0); // second controller arrived while held
        assert(sample(0,0).valid);
        assert(sample(Left,Right).bits==Left); // no cross-pad pairing
        assert(sample(0,Both).bits==0 && sample(0,Both).bits==0);
        assert(!sample(0,0).bits);
        assert(sample(0,Right).pad==Pad::ds4);
        assert(sample(Both,Both).pad==Pad::ds4);
        assert(sample(Both,Left).bits==Left);
        assert(sample(Both,0).bits==0 && sample(Both,0).bits==0);
        assert(sample(0,0).valid && sample(Both,Both).pad==Pad::ds5);
        s[0]={};
        assert(!select.pick(s).valid); // unplug owner, no handoff
        assert(!sample(Both,Both).valid);
        assert(sample(0,0).valid && sample(0,Both).pad==Pad::ds4);
        assert(!sample(0,0).bits);
    }
    std::puts("PASS multi-controller ownership, split shoulders, mirrored release and disconnect");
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
    std::puts("PASS normal and low-health holds at 24-240 FPS, PS4 / PS5 / Xbox / keyboard hints");
}
