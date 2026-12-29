// Vice Rewind, local preview. State held on the script thread only.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cmath>
namespace vice_policy {
struct Work {
    // Measurements are CPU wall times for the restore pass. They are not FPS.
    unsigned count=0, slow=0, heavy=0, quiet=0, reduced=0;
    bool busy=false;
    double worst=0, release=0, total=0, actors=0, other=0;
    void add(double ms,double actorMs,bool finalPass) {
        if(finalPass){release=ms;return;}
        ++count;
        total+=ms;
        if(ms>1000./120) ++slow;
        if(busy) ++reduced;
        if(ms>worst){worst=ms;actors=actorMs;other=(std::max)(0.,ms-actorMs);}
        // Avoid changing distance cadence for a single cold frame.
        if(ms>=4){quiet=0;if(heavy<3)++heavy;}
        else if(ms<2.6){if(quiet<20)++quiet;if(heavy) --heavy;}
        else quiet=0;
        if(heavy>=3)busy=true;
        if(quiet>=20)busy=false;
    }
    unsigned stride(float distance2, bool critical, float middle, float farAway) const {
        if(critical || distance2<=middle*middle) return 1;
        if(distance2>farAway*farAway)return busy ? 4u : 3u;
        return busy ? 3u : 2u;
    }
};
struct RescueHint {
    // Player choice only. No damage prevention, forced action, or respawn.
    double nextCheck=-1, until=-1, nextHint=-1;
    bool sample(double t,int prior,int current){
        nextCheck=t+.2;
        if(current<=0){until=-1;return false;}
        if(t<nextHint || prior<1 || current>prior*.45 || prior-current<25) return false;
        until=t+2;
        nextHint=t+25;
        return true;
    }
    bool show(double t) const {return t<until;}
    void branch(double t){until=-1;nextCheck=t+.25;nextHint=t+3;}
};
} // namespace vice_policy