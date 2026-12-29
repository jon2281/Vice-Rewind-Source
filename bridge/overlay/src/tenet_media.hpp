#pragma once
#include "spotify.hpp"
#include <cmath>
#include <cstdint>

namespace fm::tenet_media {
// No media-session objects cross threads. Metadata stays in the existing state lock.
struct Request {
    uint64_t generation = 0, sample = 0, queued = 0;
    uint32_t activation = 0, song = 0;
    int destination = 0;
    double position = 0, duration = 0;
    bool web = false;
    unsigned serial = 0;

    bool fresh(uint64_t now) const { return generation && now - queued <= 750; }
    bool matches(uint64_t now, double at, double total) const {
        // A skip, a manual scrub or a repeat of the same title may outrun the metadata poll.
        const double projected = position + double(now - sample) * 0.001;
        return fresh(now) && std::isfinite(at) && std::isfinite(total) &&
            std::abs(duration - total) <= .25 && std::abs(projected - at) <= .8 &&
            at < total && at * 1000.0 > destination && destination >= 0;
    }
};

inline bool ready(const SpotifyState& a, uint64_t now) {
    return a.target == 1 && a.found && a.desktop_app && a.playing && a.song_id &&
        !a.title.empty() && a.tenet_session && a.tenet_sample_ms &&
        now >= a.tenet_sample_ms && now - a.tenet_sample_ms <= 650 && std::isfinite(a.pos_s) && std::isfinite(a.len_s) &&
        a.pos_s > 0 && a.pos_s < a.len_s && a.len_s < 86400.0;
}

inline bool prepare(Request& slot, const SpotifyState& expected, const SpotifyState& current,
                    int destination, uint64_t now, uint32_t activation, uint64_t generation, bool web) {
    if (!ready(expected, now) || !ready(current, now) ||
        generation != expected.tenet_session || generation != current.tenet_session ||
        web != current.tenet_web || web != expected.tenet_web ||
        current.song_id != expected.song_id || current.title != expected.title ||
        current.artist != expected.artist || std::abs(expected.len_s - current.len_s) > .25 ||
        destination < 0 || destination >= current.pos_s * 1000.0 ||
        SpotifySelection::target(activation) != 1) return false;
    slot = {generation, current.tenet_sample_ms, now, activation, current.song_id,
            destination, current.pos_s, current.len_s, web};
    return true;
}

// Compare media publication times in their own clock domain. Polling the
// player's unchanged timeline later can advance its extrapolated position
// without any acknowledgement from the player.
template<class SourceTime>
constexpr bool published_after(SourceTime dispatch, SourceTime updated, SourceTime observed) noexcept {
    return dispatch > SourceTime{} && updated > dispatch && updated <= observed;
}

// A successful SMTC operation can still be ignored by the actual player. Require
// a later, independently sampled timeline near the target and away from the old one.
enum class Result { waiting, verified, unconfirmed };
struct Verification {
    Request original{};
    uint64_t sent = 0;
    bool same_duration(double duration) const noexcept {
        return std::isfinite(duration) && duration > 0 &&
               std::abs(duration - original.duration) <= .25;
    }
    Result check(uint64_t now, uint64_t generation, unsigned song, bool playing, double position,
                 double duration, bool newPublication) const noexcept {
        if (!sent || now < sent || now - sent > 1500 || generation != original.generation ||
            song != original.song || !playing || !same_duration(duration)) return Result::unconfirmed;
        if (now - sent < 140 || !newPublication || !std::isfinite(position) ||
            position < 0 || position >= duration) return Result::waiting;
        const double projected = original.destination * .001 + (now - sent) * .001;
        const double noSeek = original.position + (now - original.sample) * .001;
        return std::abs(position - projected) <= .48 && std::abs(position - noSeek) > .35
            ? Result::verified : Result::waiting;
    }
};
} // namespace fm::tenet_media
