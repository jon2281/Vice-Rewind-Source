#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
// Desktop media apps (Spotify, Apple Music, TIDAL) through the game's own sound: Windows records the app's
// audio (process loopback, Windows 10 2004+ / 11), its mixer volume is turned down to almost nothing
// so it isn't heard directly, and the recording, turned back up, goes into Custom's game feed like
// local music (car, speakers, direction, muffling, distance). Desktop apps only; browser players play directly.

namespace fm {

using LogFn = void (*)(const char* fmt, ...);

// The app's mixer volume while it is recorded (-66 dB: not heard next to the game).
constexpr float kSpotifyQuietVolume = 0.0005f;

void spotcap_start(LogFn log);
void spotcap_stop();
// on: record the target app into the game feed now; gain: Custom's volume factor (0..1);
// target: 1 = Spotify, 2 = Apple Music, 3 = TIDAL.
void spotcap_set(bool on, float gain, int target = 1);
// The native station buffer the recording goes into (game_audio; 0 = Custom's).
void spotcap_set_feed(int feed);
// True once a recording of the target app works (false: not available, app plays directly instead).
bool spotcap_ok(int target = 1);
// Extra loudness for Spotify / Apple Music through the game, in dB.
void spotcap_set_boost_db(float db);
void spotcap_set_apple_boost_db(float db);
// True if recording the target app was tried and doesn't work here: it then plays directly (full volume).
bool spotcap_failed(int target = 1);

// Last non-silent packet actually submitted for Spotify, before any user gain.
// Opening a loopback client alone does not prove that it has usable audio.
std::uint64_t spotcap_signal_ms();

// Keep an existing native Spotify mixer lease during an automatic pause.
// Never take a new one while paused or retain it on a station change.
inline bool retain_native_volume(bool held, bool play, bool feeding, bool here) {
    return play ? feeding : held && here;
}

// Windows capture is restarted after pausing. Keep the learned gain for the
// same player rather than starting every resume with the old +12 dB boost.
// Count actual stereo frames, so waiting for the first signal cannot use up
// the fade. A slow initial rise also limits peaks after a device transition.
struct SpotifyResumeLevel {
    static constexpr unsigned ramp_frames = 48000 / 5;
    unsigned position = 0;
    double mean_square = -1.0;
    double gain = 1.0;
    // A skip can reconnect the same player with very different material.
    // Compare the new lead-in with the inherited gain during the existing
    // fade. No history, filenames or PCM samples are kept by this check.
    unsigned lead_frames = 0;
    double lead_energy = 0.0;
    double inherited = 1.0;
    void begin(bool same_player) {
        position = 0;
        if (!same_player) { mean_square = -1.0; gain = 1.0; }
        lead_frames = 0;
        lead_energy = 0.0;
        inherited = gain;
    }
    void observe(double power, unsigned frames, bool stable, double target) {
        if (!stable || !std::isfinite(power) || power <= 1e-6 || !frames) return;
        if (position < ramp_frames && inherited > 1.0 && gain > 1.0) {
            lead_energy += power * frames;
            lead_frames += frames;
            // Require 30 ms of usable input. If retaining the old boost
            // would overshoot by more than 3 dB, discard only the excess.
            // A same-level pause/resume keeps its learned gain.
            if (lead_frames >= 1440 && lead_energy*gain*gain > 2.0*target*target*lead_frames) {
                const double fresh = lead_energy / lead_frames;
                mean_square = (std::max)(mean_square, fresh);
                gain = (std::min)(gain, (std::max)(1.0, target / std::sqrt(fresh)));
            }
        }
        const double alpha = (std::min)(1.0, frames / (48000.0 * 4.0));
        mean_square = mean_square < 0 ? power : mean_square + (power - mean_square) * alpha;
        const double wanted = std::clamp(target / std::sqrt(mean_square), 0.5, 16.0);
        if (position < ramp_frames) {
            // Never increase amplification in the lead-in. A quiet intro
            // can otherwise set the gain for a much louder following beat.
            gain = (std::min)(gain, wanted);
        } else {
            gain += (wanted - gain) * (std::min)(1.0, frames / (48000.0 * 1.5));
        }
    }
    float next(bool signal) {
        if (position >= ramp_frames) return 1.f;
        const float x = static_cast<float>(position) / ramp_frames;
        if (signal) ++position;
        return x * x * (3.f - 2.f * x);
    }
};

// The mixer is sampled less often than the audio packets. At a transition,
// a packet can still be at normal level when Windows reports a 0.05% session.
// Don't multiply such a packet by 2000. Allow 6 dB of ordinary peak overshoot
// and hold the safe scale for 250 ms to cover the next mixer observation.
struct SpotifyCaptureScale {
    unsigned hold = 0;
    float divisor(float mixer, float peak, unsigned frames) {
        if (!std::isfinite(mixer) || mixer < kSpotifyQuietVolume * 0.5f ||
            !std::isfinite(peak) || peak > 2.f * mixer) hold = 12000;
        if (!hold) return mixer;
        hold = frames < hold ? hold - frames : 0;
        return 1.f;
    }
};

// Latch a failed request until the next activation. No retry loop that raises
// and lowers the desktop mixer during a song. A user pause in Spotify is not
// a capture failure, and silence during a load gets a short grace period.
struct SpotifyCaptureWatch {
    enum class Failure { none, browser, device, silent, no_reader };
    Failure reason = Failure::none;
    std::uint64_t last_signal = 0, last_read = 0;
    static constexpr std::uint64_t timeout = 6000;
    // While the target is missing from Windows' media list, no PCM or
    // decoder read can be expected. Start both timers on reacquisition.
    // Do not clear a latched failure or reopen a failed device mid-song.
    void session_absent() { last_signal = last_read = 0; }
    bool failed() const { return reason != Failure::none; }
    const char* why() const {
        switch (reason) {
        case Failure::browser: return "browser player";
        case Failure::device: return "capture device unavailable";
        case Failure::silent: return "no Spotify PCM for 6 s";
        case Failure::no_reader: return "no Custom stream for 6 s";
        default: return "ready";
        }
    }
    void update(std::uint64_t now, bool desktop, bool playing, bool device_error,
                std::uint64_t signal_ms, bool game_read) {
        if (failed()) return;
        if (!desktop) { reason = Failure::browser; return; }
        if (device_error) { reason = Failure::device; return; }
        if (!playing) { last_signal = last_read = 0; return; }
        if (!last_signal) last_signal = now;
        if (!last_read || game_read) last_read = now;
        if (signal_ms > last_signal && signal_ms <= now) last_signal = signal_ms;
        if (now - last_signal >= timeout) reason = Failure::silent;
        else if (now - last_read >= timeout) reason = Failure::no_reader;
    }
};

} // namespace fm
