// Local Tenet traffic queue. GPL-3.0. Script fibers only.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace traffic_queue {
// A single recorded model may be unavailable without exhausting the pool.
// Each request gets one delayed retry, and the entire queue backs off after
// four consecutive failures. Keep the two queues independent.
struct Retry {
    double after = 0;
    bool ready(double t) const { return t >= after; }
    bool defer(double t) {
        if (after != 0) return false;
        after = t + 0.20;
        return true;
    }
};
struct Queue {
    unsigned pending = 0, failures = 0, consecutive = 0, retries = 0, recovered = 0;
    double after = 0;
    // Successful restores earn a small, bounded reserve for mixed traffic.
    // A completely failing queue still stops at 12. Four consecutive
    // failures still impose a cooldown. Never increase simultaneous jobs.
    unsigned successes = 0, blocked = 0;
    unsigned limit() const { return 12u + (successes>=48 ? 8u : successes/6u); }
    bool open(double t) const {
        return t >= after && failures + pending < limit() && pending < (blocked>=8 ? 1u : 4u);
    }
    void begin(const Retry& item) {
        ++pending;
        if (item.after) ++retries;
    }
    // Only call on the originating round, after the SDK may have yielded.
    bool finish(Retry& item, bool ok, double t, bool retryable = true) {
        --pending;
        if (ok) {
            ++successes;
            blocked = consecutive = 0;
            if (item.after) ++recovered;
            return false;
        }
        ++failures;
        ++blocked;
        if (++consecutive == 4) {
            after = t + (blocked >= 8 ? 1.0 : 0.5);
            consecutive = 0;
        }
        return retryable && failures < limit() && item.defer(t);
    }
};

inline uint64_t driverModel(uint64_t exact, bool moving, const std::vector<uint64_t>& seen, size_t i) {
    if (exact) return exact;
    if (!moving || seen.empty()) return 0;
    return seen[i % seen.size()];
}

inline bool refresh(bool model, bool driver, bool driving, double elapsed) {
    return elapsed >= 0.5 && (!model || (!driver && driving));
}
}  // namespace traffic_queue
