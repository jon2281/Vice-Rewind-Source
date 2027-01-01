// Read-only hardware smoke check, built explicitly. No input data is logged.
#include "dualsense.h"
#include <windows.h>
#include <cstdio>
int main() {
    unsigned ps4=0, ps5=0;
    unsigned valid=0, passes=0, streak=0, longest=0;
    for (unsigned run=0;run<2;++run) {
        for (unsigned i=0;i<72;++i) {
            const auto sample=vice_ds::poll(GetTickCount64());
            if (sample.valid) { ++valid; streak=0; if (vice_ds::isPS4(sample.pad)) ++ps4; else ++ps5; }
            else { ++streak; if (streak>longest) longest=streak; }
            ++passes;
            Sleep(8);
        }
        vice_ds::close();
        vice_ds::close();
    }
    std::printf("PS4 frames %u, PS5 frames %u.\n",ps4,ps5);
    std::printf("Native Sony read-only probe. Valid frames %u / %u, longest gap %u frames. Two open/close cycles finished.\n",valid,passes,longest);
    return valid>=passes-8 ? 0 : 2;
}
