// Vice Rewind private traffic test. GPL-3.0. No game calls here.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace traffic_restore {
// Inserting new cars at the front must not shift an existing actor's phase.
inline bool due(unsigned frame, unsigned phase, unsigned stride, bool release) {
    return release || stride <= 1 || (frame + phase) % stride == 0;
}

// New arrivals are kept out of view until a recorded transform has been
// applied. The script owns only those cars and drivers it actually created.
struct Stage {
    bool hidden = false;
    bool driverHidden = false;
    unsigned retries = 0;
    bool begin() { if (hidden) return false; hidden = true; return true; }
    bool addDriver() {
        if (!hidden || driverHidden) return false;
        driverHidden = true;
        return true;
    }
    // Do not render the underground-to-road interpolation frame. Re-check
    // only the exact car just placed; never wait on an unrelated vehicle.
    bool ready(bool first, bool drifted) {
        if (!hidden || first) return false;
        if (!drifted) return true;
        ++retries;
        return false;
    }
    bool failed() const { return hidden && retries>=3; }
    static bool atTarget(float distanceSquared) {
        return std::isfinite(distanceSquared) && distanceSquared>=0.f && distanceSquared<=0.25f;
    }
    template<class ShowCar, class ShowDriver>
    bool place(ShowCar car, ShowDriver driver) {
        if (!hidden) return false;
        car();
        if (driverHidden) driver();
        *this = {};
        return true;
    }
};

// Keep the original chronological order for ties. An untried car which is
// due now outranks another attempt at a previously refused car. Prefer a
// short window to put a driver in a moving car before it reaches the road.
inline unsigned rank(double cursor, double last, bool retry, bool driven) {
    const unsigned wait = last >= cursor - 0.6 ? 0u : 1u;
    return 4u * wait + 2u * unsigned(retry) + unsigned(!driven);
}
template<class Iter, class Eligible>
Iter best(Iter start, Iter end, double cursor, Eligible eligible) {
    auto found = end;
    unsigned lowest = 8;
    for (auto i = start; i != end; ++i) {
        if (!eligible(*i)) continue;
        const unsigned score = rank(cursor,i->to,i->carTry.after != 0,i->wantsDriver);
        if (score >= lowest) continue;
        found = i;
        lowest = score;
        if (!score) break;
    }
    return found;
}

// This reports differences between requested positions, not screen-space
// measurements. Keep first placement out of the height statistics.
struct Observations {
    unsigned staged=0, placed=0, hiddenDrivers=0, reanchored=0, repairs=0, checked=0;
    unsigned steps=0, mismatches=0, unavailableProps=0, unplaced=0;
    float maxStep=0, maxError=0;
    void step(float current, float target) {
        const float d=std::fabs(current-target);
        if (!std::isfinite(d)) return;
        maxStep=(std::max)(maxStep,d);
        if (d>0.50f) ++steps;
    }
    bool drift(float current, float target) {
        const float d=std::fabs(current-target);
        if (!std::isfinite(d)) return false;
        ++checked;
        maxError=(std::max)(maxError,d);
        if (d<=0.15f) return false;
        ++mismatches;
        return true;
    }
};
} // namespace traffic_restore
