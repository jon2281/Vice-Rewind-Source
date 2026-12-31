// Extra updates only for traffic at reduced cadence during a rewind.
// Reuse the normal restore path, including seating and vehicle damage.
// No new samples, road probes, changes to the recording or height clamping.
#pragma once
#include "timeline.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <iterator>

namespace traffic_motion {

// Ask only whether to bring an update forward. Never apply this estimate.
// Reject missing data, hard cuts, rail vehicles and extrapolation.
// Use the same adjacent pair, fraction and movement test as Timeline::at,
// without copying the State or allocating an interpolated skeleton.
inline std::optional<float> between(const Timeline::Track& track, double cursor) {
    if (track.size() < 2 || !std::isfinite(cursor) ||
        cursor < track.front().t || cursor >= track.back().t) return {};
    const auto next = std::upper_bound(track.begin(), track.end(), cursor,
        [](double t, const State& s) {return t < s.t;});
    if (next == track.begin() || next == track.end()) return {};
    const State& a = *std::prev(next);
    const State& b = *next;
    const double seconds = b.t - a.t;
    if (!a.isVehicle || !b.isVehicle || a.rails || b.rails || seconds <= 0.0 ||
        seconds > kGone || !moved(a,b)) return {};
    const float f = static_cast<float>((cursor - a.t) / seconds);
    const float z = a.pos.z + (b.pos.z - a.pos.z) * f;
    return std::isfinite(z) ? std::optional<float>(z) : std::nullopt;
}

struct Totals {
    unsigned earlyChecks=0, intermediate=0, waiting=0, sampled=0;
    unsigned nearSteps=0, distantSteps=0, unknownSteps=0, playerSteps=0, hiddenSteps=0;
    unsigned rightSteps=0, rightDrift=0, afterGap=0;
};

// The original per-actor scheduling is always honored. These slots apply
// only to otherwise skipped ticks. A busy street must not uncap the work.
struct Pass {
    static constexpr unsigned maxChecks=3, maxMoves=3;
    static constexpr float movement=0.22f;
    unsigned checks=0, moves=0;
    bool extra(bool verify, bool applied, float lastZ, const Timeline::Track& track,
               double cursor, Totals& stats) {
        if (verify) {
            if (checks >= maxChecks) {++stats.waiting;return false;}
            ++checks;
            ++stats.earlyChecks;
            return true;
        }
        if (!applied || moves >= maxMoves || !std::isfinite(lastZ)) return false;
        ++stats.sampled;
        const auto z=between(track,cursor);
        if (!z || std::fabs(*z - lastZ) < movement) return false;
        ++moves;
        ++stats.intermediate;
        return true;
    }
};

// 'Right' is only a camera-relative direction. These counters do not imply
// that the car was on screen, on a particular road or visibly moved.
inline bool aheadRight(const Shot& camera, const Vector3& point) {
    const Vector3 local=framing(camera.pos,camera.rot,point);
    return std::isfinite(local.x) && std::isfinite(local.y) && local.y > 0.0f && local.x > 0.5f;
}
inline void classify(Totals& counts, bool step, bool drift, bool hidden,
                     bool player, bool hasDistance, bool nearPlayer, bool afterGap,
                     bool aheadAndRight) {
    if (hidden || player) {
        if (step) ++(hidden ? counts.hiddenSteps : counts.playerSteps);
        return;
    }
    if (step) {
        if (hasDistance) ++(nearPlayer ? counts.nearSteps : counts.distantSteps);
        else ++counts.unknownSteps;
        if (afterGap) ++counts.afterGap;
        if (aheadAndRight) ++counts.rightSteps;
    }
    if (drift && aheadAndRight) ++counts.rightDrift;
}
} // namespace traffic_motion
