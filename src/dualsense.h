// Vice Rewind | Native Sony shoulder input, revised 2027-01-01. GPL-3.0.
// Report layouts follow the Sony input used by Vice Air / kunaiss's
// GTA-6-Custom-Radio-Station (src/ds_pad.cpp). Only L1 and R1 leave the reader.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace vice_ds {
using Tick = std::uint64_t;
constexpr unsigned Left=1, Right=2, Both=Left|Right;
enum class Pad { none, ds4, adapter, ds5 };
constexpr bool isPS4(Pad p) { return p==Pad::ds4 || p==Pad::adapter; }
struct Sample { bool valid=false; unsigned bits=0; Pad pad=Pad::none; };

constexpr Pad identify(unsigned vendor,unsigned product,unsigned page,unsigned usage) {
    if (vendor!=0x054c || page!=1 || usage!=5) return Pad::none;
    switch(product) {
        case 0x05c4: case 0x09cc: return Pad::ds4;
        case 0x0ba0: return Pad::adapter;
        case 0x0ce6: case 0x0df2: return Pad::ds5;
        default: return Pad::none;
    }
}
constexpr bool supported(unsigned vendor,unsigned product,unsigned page,unsigned usage) {
    return identify(vendor,product,page,usage)!=Pad::none;
}
constexpr bool validSize(Pad p,std::size_t n) {
    if (p==Pad::adapter) return n==64;
    return (p==Pad::ds4 || p==Pad::ds5) && (n==64 || n==10 || n==78);
}
inline Sample decode(Pad p,const unsigned char* r,std::size_t n) {
    if (!r || !validSize(p,n)) return {};
    // The same USB ID/length has different button offsets. On a DS4,
    // interpreting byte 9 as shoulders would turn R2 pressure into L1/R1.
    if (r[0]==0x01) {
        if (p==Pad::adapter && (r[31]&4)) return {}; // Sony dongle has no pad
        // Windows may pad the short wireless report to 78 bytes.
        const unsigned offset=p==Pad::ds5 && n==64 ? 9u : 6u;
        return {true,r[offset]&Both,p};
    }
    if (n!=78) return {};
    if (p==Pad::ds4 && r[0]==0x11 && (r[1]&0x80)) return {true,r[8]&Both,p};
    if (p==Pad::ds5 && r[0]==0x31) return {true,r[10]&Both,p};
    return {};
}

// Lock a press to one physical collection until release. A mirrored controller,
// a second player or a pad reconnected with a bumper down must first go neutral.
// Never OR two pads together or continue an interrupted hold on another pad.
constexpr std::size_t padCount=4;
using Samples=std::array<Sample,padCount>;
struct Selection {
    std::size_t owner=padCount;
    std::array<bool,padCount> neutral{};
    Sample pick(const Samples& reports) {
        const auto previous=owner;
        Sample idle{};
        for (std::size_t i=0;i<padCount;++i) {
            const auto s=reports[i];
            const bool ready=neutral[i];
            neutral[i]=s.valid && !s.bits;
            if (neutral[i] && !idle.valid) idle=s;
            if (owner==padCount && ready && s.valid && s.bits) owner=i;
        }
        if (owner==padCount) return idle;
        const auto s=reports[owner];
        if (previous!=padCount && (!s.valid || !s.bits)) owner=padCount;
        return s;
    }
};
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
bool ps4Unavailable();
void close();
bool foreground();
} // namespace vice_ds
