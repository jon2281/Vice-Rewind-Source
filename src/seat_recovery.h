#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

// No game calls or retained timeline references. These rules also run in the offline tests.
namespace seat_guard {
inline bool recorded(int seat) { return seat >= -1 && seat < 8; }
template<class Ref> struct Attempts {
    Ref car{};
    int seat = 0, tries = 0, total = 0;
    void target(Ref next, int index) {
        if (car != next || seat != index) {
            car = next;
            seat = index;
            tries = 0;
        }
    }
    bool take(int limit) {
        if (tries >= limit || total >= 3 * limit) return false;
        ++tries;
        ++total;
        return true;
    }
};
template<class Ref> bool canPlace(Ref ped, Ref occupant, int index) {
    return ped.valid() && recorded(index) && (!occupant.valid() || occupant == ped);
}

// Require consecutive samples up to and including the release frame. A single
// observation, a recent entry, a gap, or a scripted task is insufficient.
template<class Track, class Ref>
bool stable(const Track& t, double cursor, Ref car, int index) {
    if (!car.valid() || !recorded(index)) return false;
    auto it = std::upper_bound(t.begin(), t.end(), cursor,
        [](double time, const auto& row) { return time < row.t; });
    double last = cursor;
    unsigned samples = 0;
    while (it != t.begin()) {
        const auto& row = *--it;
        if (last - row.t > 0.20 || row.vehicle != car || row.seat != index ||
            row.dead || row.down || row.jacked || row.doing.slot == 3) return false;
        ++samples;
        if (cursor - row.t >= 0.18) return samples >= 2;
        last = row.t;
    }
    return false;
}

enum class State { exact, detached, occupied, moving, unsafe, invalid };
enum class Action { wait, place, held, recovered, left, missed, occupied, moving, unsafe, invalid, expired };
constexpr unsigned windowMs = 360, finalMs = 240, firstMs = 55, lastWriteMs = 165;
constexpr unsigned capacity = 6, perFrame = 2;

struct Watch {
    bool confirmed = false;
    bool attempted = false;
    unsigned due = firstMs;
    bool done = false;

    Action see(unsigned age, State state) {
        if (done || age < due) return Action::wait;
        done = true;
        if (age >= windowMs) return Action::expired;
        switch (state) {
        case State::invalid:  return Action::invalid;
        case State::unsafe:   return Action::unsafe;
        case State::occupied: return Action::occupied;
        case State::moving:   return Action::moving;
        case State::exact:
            if (age >= finalMs) return !confirmed || recovered || attempted ? Action::recovered : Action::held;
            // Once exact, no later exit can trigger another placement.
            if (!confirmed) recovered = true;
            confirmed = true;
            due = finalMs;
            done = false;
            return Action::wait;
        case State::detached:
            if (confirmed) return Action::left;
            if (attempted || age > lastWriteMs) return Action::missed;
            attempted = true;
            done = false;
            due = finalMs;
            return Action::place;
        }
        return Action::invalid;
    }
    bool recovered = false;
};

template<class Ref> struct Slot {
    Ref ped{}, car{};
    int index = 0;
    uint64_t pedModel = 0, carModel = 0;
    Watch watch{};
    float metresSq = 0;
};

template<class Ref> struct Batch {
    std::array<Slot<Ref>, capacity> jobs{};
    unsigned count = 0;
    uint64_t start = 0;
    static bool prefer(const Slot<Ref>& a, const Slot<Ref>& b) {
        if (a.watch.confirmed != b.watch.confirmed) return !a.watch.confirmed;
        return a.metresSq < b.metresSq;
    }
    void offer(const Slot<Ref>& candidate) {
        if (count < capacity) jobs[count++] = candidate;
        else {
            auto worst = std::max_element(jobs.begin(), jobs.end(), prefer);
            if (prefer(candidate, *worst)) *worst = candidate;
        }
    }
    void begin(uint64_t time) {
        start = time;
        std::sort(jobs.begin(), jobs.begin() + count, prefer);
    }
    void clear() { count = 0; start = 0; }
    bool due(uint64_t time) const {
        for (unsigned i=0; i<count; ++i)
            if (!jobs[i].watch.done && time-start >= jobs[i].watch.due) return true;
        return false;
    }
    template<class Check, class Report>
    bool poll(uint64_t time, Check check, Report report) {
        const uint64_t age = time - start;
        unsigned budget = perFrame;
        bool pending = false;
        for (unsigned i=0; i<count; ++i) {
            auto& slot = jobs[i];
            auto& w = slot.watch;
            if (w.done) continue;
            if (age >= windowMs) {
                w.done = true;
                report(slot, Action::expired);
            } else if (age >= w.due && budget) {
                --budget;
                const State state = check(slot);
                report(slot, w.see(static_cast<unsigned>(age), state));
            }
            pending |= !w.done;
        }
        if (!pending) clear();
        return pending;
    }
};
} // namespace seat_guard
