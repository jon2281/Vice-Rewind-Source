// Vice Rewind | Native DualSense shoulder pair. GPL-3.0.
// Button layouts match the Sony reports used in Vice Air / kunaiss's
// GTA-6-Custom-Radio-Station (src/ds_pad.cpp). Only L1 and R1 are exposed.
#pragma once
#include <cstddef>
#include <cstdint>

namespace vice_ds {
using Tick = std::uint64_t;
constexpr unsigned Left=1, Right=2, Both=Left|Right;
struct Sample { bool valid=false; unsigned bits=0; };
constexpr bool supported(unsigned vendor,unsigned product,unsigned page,unsigned usage) {
    return vendor==0x054c && (product==0x0ce6 || product==0x0df2) && page==1 && usage==5;
}
inline Sample decode(const unsigned char* r,std::size_t n) {
    if (!r || !n) return {};
    // Windows can pad a short Bluetooth report to the full BT length.
    if (r[0]==0x01 && n==64) return {true,r[9]&Both}; // USB
    if (r[0]==0x01 && (n==10 || n==78)) return {true,r[6]&Both};
    if (r[0]==0x31 && n==78) return {true,r[10]&Both}; // extended BT
    return {};
}
struct Recent {
    Sample last{};
    Tick when=0;
    void push(Sample in, Tick now) { last=in; when=now; }
    // Never carry an old "pressed" snapshot through a 100 ms rescue hold.
    static constexpr Tick freshnessMs=50;
    Sample read(Tick now) const { return now>=when && now-when<=freshnessMs ? last : Sample{}; }
};

// Capture only a fresh simultaneous pair, never L1 on its own. L1 already
// held for the item wheel followed by R1 to page through it is not a pair.
// A remaining shoulder stays masked until release, but cannot start another
// rewind. Neither a reconnected pad nor one held over a menu can re-arm.
struct Request { bool pair=false, mask=false, started=false; Tick leadMs=0; };
struct Chord {
    bool ready=false, tracking=false, captured=false, released=false, expired=false;
    Tick first=0;
    Request step(Sample in, bool permitted, Tick now, Tick together) {
        if (!in.valid || !permitted || (in.bits & ~Both)) { *this={}; return {}; }
        if (!in.bits) {
            const bool tail=captured;
            *this={}; ready=true;
            return {false,tail,false,0};
        }
        if (!ready) return {};
        if (!tracking) { tracking=true; first=now; }
        if (now<first) { *this={}; return {}; }
        const Tick delta=now-first;
        if (!captured && delta>together) expired=true;
        if (expired) return {};
        bool start=false;
        if (!captured && in.bits==Both) { captured=true; start=true; }
        if (captured && in.bits!=Both) released=true;
        return {captured && !released,captured,start,start ? delta : 0};
    }
};

// No device registration, no output reports, no remapping. Called on the
// main script fiber. A direct pad never contributes half of an SDK combo.
Sample poll(Tick now);
void close();
bool foreground();
} // namespace vice_ds
