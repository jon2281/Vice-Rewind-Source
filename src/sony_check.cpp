// Vice Rewind, GPL-3.0. Read only. No device output, hooks or stored identifiers.
// --ds4 accepts only a Windows-visible DS4. --ps5-as-ps4 creates two local
// test packets. No driver, virtual device or OS-wide mapping is installed.
#include "dualsense.h"
#include "recovery.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
namespace vice_ds { void checkOnly(bool ds4); }
using namespace vice_ds;

namespace {
Sample convert(Sample ps5) {
    if (!ps5.valid || ps5.pad!=Pad::ds5 || (ps5.bits&~Both)) return {};
    // Independent DS4 v1/v2-shaped USB inputs. R2 deliberately disagrees.
    unsigned char usb[64]{};
    usb[0]=1;
    usb[1]=usb[2]=usb[3]=usb[4]=128;
    usb[5]=8;
    usb[6]=static_cast<unsigned char>((ps5.bits&Left ? 0x01u:0u) | (ps5.bits&Right ? 0x02u:0u));
    usb[9]=static_cast<unsigned char>(ps5.bits ? 0u : 255u);
    const auto v1=decode(identify(0x054c,0x05c4,1,5),usb,sizeof usb);
    const auto v2=decode(identify(0x054c,0x09cc,1,5),usb,sizeof usb);
    if (!v1.valid || !v2.valid || v1.pad!=Pad::ds4 || v2.pad!=Pad::ds4 ||
        v1.bits!=ps5.bits || v2.bits!=v1.bits) return {};
    return v1;
}
struct Test {
    vice_ds::Chord chord{};
    vice_recovery::ShoulderHold hold{};
    Tick last=0;
    int stage=0;
    unsigned passes=0;
    bool step(Sample input,Tick now) {
        const bool gap=last && (now<last || now-last>150);
        const double dt=(!last || gap) ? 0. : double(now-last)*.001;
        last=now;
        if (gap || !input.valid || !isPS4(input.pad)) {
            chord={}; hold={};
            stage=0; passes=0;
            return false;
        }
        const auto req=chord.step(input,true,now,250);
        const auto elapsed=hold.update(req.pair,dt);
        if (stage==0 && !input.bits) stage=1;
        else if (stage==1 && input.bits==Left && !req.mask) stage=2;
        else if (stage==2) {
            if (input.bits==Both || req.mask) stage=0;
            else if (!input.bits) stage=3;
        } else if (stage==3 && req.pair && elapsed>=.300) {
            ++passes; stage=4;
        } else if (stage==4 && !input.bits) {
            if (passes==2) return true;
            stage=3;
        }
        return false;
    }
};
int checkLogic() {
    for (const auto hz : {24u,30u,60u,90u,120u,144u,240u}) {
        Test t{};
        bool ok=false;
        for (unsigned i=0;i<3*hz && !ok;++i) {
            const auto ms=1000u*i/hz;
            const unsigned b=ms>=200 && ms<400 ? Left :
                (ms>=750 && ms<1400) || (ms>=1650 && ms<2300) ? Both : 0u;
            ok=t.step(convert({true,b,Pad::ds5}),1000+ms);
        }
        if (!ok || t.passes!=2) return 2;
    }
    if (convert({true,Both,Pad::ds4}).valid || convert({}).valid) return 3;
    std::puts("PASS synthetic DS5 -> DS4 v1 and v2, L1 alone, two holds and two releases, 24-240 FPS.");
    return 0;
}
int run(bool direct) {
    checkOnly(direct);
    std::puts(direct ? "Vice Rewind | direct DS4 only (physical or virtual). PS5 input excluded."
                     : "Vice Rewind | PS5 to PS4 software test. No Windows emulation or game input.");
    std::puts("Waiting for controller. Release both bumpers. Times out in 2 minutes.");
    std::fflush(stdout);
    Test t{};
    const auto start=GetTickCount64();
    int lastStage=0;
    while (GetTickCount64()-start<120000) {
        const auto now=GetTickCount64();
        const auto raw=poll(now);
        const Sample s=direct ? raw : convert(raw);
        const bool ok=t.step(s,now);
        if (ok) {
            std::puts(direct ? "PASS Windows DS4 input. L1 alone, two holds and releases."
                             : "PASS live PS5 -> simulated PS4 v1 and v2. L1 alone, two holds and releases.");
            std::puts("The game and Tequila were not tested.");
            return 0;
        }
        if (lastStage!=t.stage) {
            switch(t.stage) {
                case 0: std::puts("Reset. Check the connection and release both bumpers."); break;
                case 1: std::puts("1/3  Press L1 alone, then release it."); break;
                case 2: std::puts("L1 alone is clear. Release it."); break;
                case 3: std::puts(t.passes ? "3/3  Repeat L1 + R1 together. Hold half a second." :
                                             "2/3  Press L1 + R1 together. Hold half a second."); break;
                case 4: std::puts("Hold detected. Release both."); break;
            }
            std::fflush(stdout); lastStage=t.stage;
        }
        Sleep(5);
    }
    std::puts("Incomplete. No full sequence received.");
    return 2;
}
}
int main(int argc,char** argv) {
    if (argc==2 && std::strcmp(argv[1],"--self-test")==0) return checkLogic();
    if (argc>2 || (argc==2 && std::strcmp(argv[1],"--ds4") && std::strcmp(argv[1],"--ps5-as-ps4"))) {
        std::puts("sony_check [--ds4 | --ps5-as-ps4 | --self-test]"); return 1;
    }
    const int result=run(argc==2 && std::strcmp(argv[1],"--ds4")==0);
    close();
    if (argc==1) { std::puts("Press Enter to exit."); std::getchar(); }
    return result;
}
