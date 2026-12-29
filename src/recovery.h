// Vice Rewind offline experiment. Values and conditions as described in the
// VISE Menu criminal_profile.hpp (1.0.2.1, ACDevkit/Kerosene research).
#pragma once
#include <cmath>
#include <cstdint>
namespace vice_recovery {
constexpr uint32_t jason = 0x257E5BACu, lucia = 0x2FE5AF54u;
inline uint32_t leadKey(uint32_t h){
    return h==0x072B3FF4u ? jason : h==0xD058819Fu ? lucia : 0u;
}
struct Profile {
    uint32_t key=0;
    float value=0;
    int level=0, condition=-1;
    int expected() const {return value>-11?7:value>-41?5:value>-71?4:2;}
    bool valid() const {
        return (key==jason || key==lucia) && std::isfinite(value) && value>=-100 && value<=10 &&
               condition==0 && level==expected();
    }
};
inline bool same(const Profile& a,const Profile& b){
    return a.valid() && b.valid() && a.key==b.key && a.level==b.level &&
           std::fabs(a.value-b.value)<0.001f;
}
enum class Action { skip, unchanged, conflict, observe, restore };
inline Action plan(const Profile& past,const Profile& press,const Profile& live,
                   double age,bool enabled){
    if(!past.valid() || !press.valid() || !live.valid() || past.key!=press.key ||
        press.key!=live.key || !std::isfinite(age) || age<0 || age>0.30) return Action::skip;
    if(same(past,live)) return Action::unchanged;
    // An independent change (including a trainer lock) or a change occurring
    // after the button press must never be overwritten.
    if(!same(press,live)) return Action::conflict;
    return enabled ? Action::restore : Action::observe;
}
struct Verification {
    Profile target{};
    double due=0;
    bool pending=false;
    void begin(Profile p,double now) {target=p;due=now+1;pending=true;}
    void reset() {*this={};}
    enum class Result {none,expired,matched,different};
    Result check(double now,Profile live){
        if(!pending || now<due)return Result::none;
        pending=false;
        if(now>due+.75 || !live.valid() || target.key!=live.key)return Result::expired;
        return same(target,live)? Result::matched : Result::different;
    }
};
enum class Boundary { clear, lost, dead, fading, replaced };
inline const char* boundaryText(Boundary b) {
    switch(b){
        case Boundary::dead: return "Rewind: death boundary, previous life closed";
        case Boundary::lost: return "Rewind: no active player, clearing history";
        case Boundary::fading: return "Rewind: screen transition, clearing history";
        case Boundary::replaced: return "Rewind: player changed, clearing history";
        default: return "";
    }
}
// Time only, not modified health or automatic activation. LB and RB must
// still be pressed together. Keyboard users already have an instant key.
// The elapsed frame before a button-down sample does not count as hold time.
// This also protects against one-frame taps following a 100 ms stall.
struct ShoulderHold {
    double elapsed=0;
    bool down=false;
    double update(bool both,double dt){
        elapsed=(both && down) ? elapsed+dt : 0.;
        down=both;
        return elapsed;
    }
};
inline double holdThreshold(bool hint,bool recoveryReady,double normal){
    return hint && recoveryReady ? .1 : normal;
}
} // namespace vice_recovery