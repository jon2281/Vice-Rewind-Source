// Local speech protection. GPL-3.0. No text, audio, line handles or persistence.
#pragma once
#include <array>
#include <cstdint>
#include <cstddef>

namespace speech_guard {
constexpr unsigned nearby = 6;
constexpr float reachSq = 144.0f;

// A silent participant is worth protecting, but cannot match a speaking actor.
// Context identifiers are reusable. A match is not proof of the same line.
template<class Id> struct Sample {
    struct Voice { Id who{}; uint32_t context = 0; };
    std::array<Voice, nearby + 1> active{};
    unsigned count = 0;
    double time = -1;
    const Voice* find(const Id& who) const {
        for (unsigned i = 0; i < count; ++i) if (active[i].who == who) return &active[i];
        return nullptr;
    }
    void add(const Id& who, bool speaking, bool member, uint32_t context) {
        if ((speaking || member) && count < active.size() && !find(who))
            active[count++] = {who, speaking ? context : 0u};
    }
};

template<class Id> class History {
    std::array<Sample<Id>, 160> samples_{};
    std::size_t next_ = 0, count_ = 0;
    const Sample<Id>& last(std::size_t i = 0) const {
        return samples_[(next_ + samples_.size() - 1 - i) % samples_.size()];
    }
public:
    void clear() {
        while (count_) pop();
    }
    void add(const Sample<Id>& sample) {
        if (count_ && sample.time < last().time) clear();
        samples_[next_] = sample;
        next_ = (next_ + 1) % samples_.size();
        if (count_ < samples_.size()) ++count_;
    }
    Sample<Id> at(double t) const {
        for (std::size_t i = 0; i < count_; ++i) {
            const auto& s = last(i);
            if (s.time > t) continue;  // never infer an actor from a future sample
            if (t - s.time <= .24) return s;
            break;
        }
        return {};
    }
    void cut(double t) { while (count_ && last().time >= t) pop(); }
private:
    void pop() {
        next_ = (next_ + samples_.size() - 1) % samples_.size();
        samples_[next_] = {};
        --count_;
    }
};

template<class Id> struct Check {
    Sample<Id> target{};
    std::array<bool, nearby + 1> seen{};
    unsigned eligible = 0, matches = 0;
    void begin(const Sample<Id>& s) {
        *this = {};
        target = s;
        for (unsigned i = 0; i < target.count; ++i) if (target.active[i].context) ++eligible;
    }
    void observe(const Sample<Id>& live) {
        for (unsigned i = 0; i < target.count; ++i) {
            const auto& src = target.active[i];
            if (seen[i] || !src.context) continue;
            const auto* dst = live.find(src.who);
            if (dst && dst->context == src.context) {
                seen[i] = true;
                ++matches;
            }
        }
    }
};

// Short-lived cache for one hold sweep or the release pass. Unknown actors in
// the immediate conversation area keep their existing tasks when budget runs out.
template<class Id> class Probe {
    std::array<Id, nearby> ids_{};
    std::array<bool, nearby> keep_{};
    unsigned used_ = 0;
public:
    template<class F> bool protect(const Id& who, bool close, F read) {
        for (unsigned i = 0; i < used_; ++i) if (ids_[i] == who) return keep_[i];
        if (!close) return false;
        if (used_ == nearby) return true;
        ids_[used_] = who;
        keep_[used_] = read(who);
        return keep_[used_++];
    }
};
} // namespace speech_guard
