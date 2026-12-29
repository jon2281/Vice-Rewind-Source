#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace viceair {
// A timed break borrows the in-game station. If a reliable track clock is
// available, borrow it at the tail instead of after the next song has begun.
// An unclocked source can still use its normal, unforced track boundary.
struct NewsWindow {
    using Clock=std::uint64_t;
    enum class Slot { defer, change, tail };
    Clock quietUntil=0, retryAt=0;
    unsigned misses=0;
    bool hasClock=false;
    int seenSource=-1;
    void transport(Clock now){
        quietUntil=std::max(quietUntil,Clock(now+8000));
    }
    bool quiet(Clock now)const{return now<quietUntil;}
    bool allowed(Clock now)const{return !quiet(now) && now>=retryAt;}
    unsigned miss(Clock now){
        // The configured interval is a minimum. Only back off after an
        // unsuccessful timed search. Do not accumulate make-up bulletins.
        misses=std::min(4u,misses+1);
        const unsigned seconds=60u<<(misses-1);
        retryAt=now+Clock(seconds)*1000;
        return seconds;
    }
    void found(){misses=0;retryAt=0;}
    Slot slot(Clock now,int source,double position,double duration,bool busy){
        if(seenSource!=source){seenSource=source;hasClock=false;}
        const bool clock=std::isfinite(duration) && duration>0. && duration<86400. &&
            std::isfinite(position) && position>=0. && position<=duration;
        if(clock && position>0.)hasClock=true;
        if(busy || source<0 || !allowed(now))return Slot::defer;
        if(clock){
            const double left=duration-position;
            return duration>=20. && position>0. && left>=0.25 && left<=1.5 ?
                Slot::tail:Slot::defer;
        }
        // A momentarily missing clock at a metadata handoff is not evidence
        // of a natural end. Never grab the first notes of the following song.
        return hasClock?Slot::defer:Slot::change;
    }
};

// Count actual changes separately from skip requests. Some game stations
// repeat an id for multiple ticks or publish its duration one tick late.
struct BreakSearch {
    static constexpr int limit=14;
    static constexpr double timeout=2.;
    unsigned last=0;
    int requests=0,changed=0,wrongLength=0,filtered=0,noClock=0,refused=0;
    bool classified=true;
    void start(unsigned current){*this={};last=current;}
    bool examine(unsigned id,double duration){
        if(!id)return false;
        if(id!=last){last=id;classified=false;++changed;}
        if(classified || !(std::isfinite(duration) && duration>0.))return false;
        classified=true;
        if(duration<40. || duration>120.){++wrongLength;return false;}
        return true;
    }
    bool done(double elapsed,double wait)const{
        return elapsed>=timeout || (requests>=limit && wait<=0.);
    }
    bool maySkip(double elapsed,double wait)const{
        return elapsed<timeout && requests<limit && wait<=0.;
    }
};
}
