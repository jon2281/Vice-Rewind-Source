#include "main.h"

#include "audio.h"
#include "scene_guard.h"

#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace audio {

namespace {

// Build 1.0.2.1 spatial audio output channel copy (called per output channel inside 0x43ADF30 just before
// ISpatialAudioObjectRenderStream::EndUpdatingAudioObjects): copies `byteCount` bytes (float32 mono) for `channel`
// into the ISpatialAudioObject output buffer. Works identically for stereo, 5.1, 7.1/8ch, Spatial Audio and VODKA fallback.
constexpr size_t kCopyChannel = 0x5267620;
constexpr size_t kOutputCalls[] = {0x43AE06C, 0x43AE4BE};  // where the two loops over the output channels call it from
constexpr char kCopyPrologue[] = "\x41\x57\x41\x56\x56\x57\x55\x53\x48\x83\xec\x58";
constexpr uint32_t kSampleRate = 48000;
constexpr uint32_t kMaxChannels = 12;
constexpr double kRingSeconds = 16.0;
constexpr uint32_t kFadeFrames = 256;  // ~5.3 ms at 48 kHz: smooths rewind entry/exit without clicks

struct SpinLock {
    std::atomic_flag flag = ATOMIC_FLAG_INIT;
    void lock() { while (flag.test_and_set(std::memory_order_acquire)) YieldProcessor(); }
    void unlock() { flag.clear(std::memory_order_release); }
};

using CopyChannelFn = void (*)(void*, float*, uint32_t, uint32_t);

CopyChannelFn g_copyChannel = nullptr;
uintptr_t g_game = 0;
// The game plays several streams at once, each with its own channel 0, 1...: a ring for every channel of every stream.
struct Track {
    SpinLock lock;
    RingBuffer ring;
};
Track g_tracks[kMaxStreams][kMaxChannels];
std::atomic<void*> g_streams[kMaxStreams] = {};
std::atomic<bool> g_rewinding{false};
std::atomic<uint32_t> g_seenChannels{0};
std::atomic<int> g_callbacks{0};

template <class F>
void eachTrack(F f) {
    for (auto& stream : g_tracks)
        for (Track& t : stream) {
            t.lock.lock();
            f(t.ring);
            t.lock.unlock();
        }
}

void onCopyChannel(void* ring, float* outBuf, uint32_t byteCount, uint32_t channel) {
    const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress()) - g_game;
    g_copyChannel(ring, outBuf, byteCount, channel);
    // The game copies sounds on their way INTO its mix with it too: reversed there, or kept with the output, they crackle.
    if (from != kOutputCalls[0] && from != kOutputCalls[1]) return;
    if (vice_scene::blocked()) return;  // Original output is already in outBuf.
    if (!outBuf || byteCount < 4 || (byteCount & 3u) != 0) return;
    const uint32_t frames = byteCount / 4;
    g_callbacks.fetch_add(1, std::memory_order_relaxed);
    const int stream = streamSlot(g_streams, ring);
    if (channel >= kMaxChannels || stream < 0) {
        if (g_rewinding.load(std::memory_order_acquire)) memset(outBuf, 0, byteCount);
        return;
    }
    uint32_t prev = g_seenChannels.load(std::memory_order_relaxed);
    while (channel + 1 > prev && !g_seenChannels.compare_exchange_weak(prev, channel + 1, std::memory_order_relaxed)) {}

    Track& t = g_tracks[stream][channel];
    t.lock.lock();
    if (vice_scene::blocked()) { t.lock.unlock(); return; }
    // Select mode under the same lock as the ring snapshot/commit. A callback
    // between two channels' transitions cannot write through a pending cut.
    if (!t.ring.reversing()) {
        if (!t.ring.ready()) t.ring.init(kSampleRate, 1, kRingSeconds);
        t.ring.pushFloat(outBuf, frames);
        if (t.ring.resumeFadeLeft() > 0) t.ring.applyResumeFade(outBuf, frames);
    } else {
        t.ring.pullReversedFloat(outBuf, frames);
    }
    t.lock.unlock();
}

}  // namespace

int streamSlot(std::atomic<void*> (&known)[kMaxStreams], void* stream) {
    for (int i = 0; i < kMaxStreams; i++) {
        void* there = known[i].load(std::memory_order_acquire);
        if (there == stream || (!there && (known[i].compare_exchange_strong(there, stream) || there == stream))) return i;
    }
    return -1;
}

void RingBuffer::init(uint32_t sampleRate, uint32_t channels, double seconds) {
    rate_ = sampleRate;
    channels_ = channels;
    capFrames_ = static_cast<uint32_t>(std::max(1.0, seconds) * sampleRate);
    data_.assign(static_cast<size_t>(capFrames_) * channels_, 0.0f);
    clear();
}

void RingBuffer::clear() {
    writePos_ = readPos_ = 0;
    avail_ = rewindAvail_ = 0;
    worldLimit_ = worldLeft_ = 0;
    reversing_ = false;
    fadeInDone_ = resumeFade_ = 0;
}

void RingBuffer::pushFloat(const float* samples, uint32_t frames) {
    if (reversing_ || !capFrames_ || !channels_ || !frames) return;
    if (frames >= capFrames_) {
        const uint32_t skip = frames - capFrames_;
        memcpy(data_.data(), samples + static_cast<size_t>(skip) * channels_, static_cast<size_t>(capFrames_) * channels_ * sizeof(float));
        writePos_ = capFrames_;
        avail_ = capFrames_;
        return;
    }
    const uint32_t start = static_cast<uint32_t>(writePos_ % capFrames_);
    const uint32_t first = std::min(frames, capFrames_ - start);
    memcpy(data_.data() + static_cast<size_t>(start) * channels_, samples, static_cast<size_t>(first) * channels_ * sizeof(float));
    if (first < frames) {
        const uint32_t rest = frames - first;
        memcpy(data_.data(), samples + static_cast<size_t>(first) * channels_, static_cast<size_t>(rest) * channels_ * sizeof(float));
    }
    writePos_ += frames;
    avail_ = std::min(capFrames_, avail_ + frames);
}

uint32_t RingBuffer::framesFor(double seconds) const {
    if (!std::isfinite(seconds) || seconds <= 0.0) return 0;
    // Streams first seen mid-rewind have no ring yet but still run at 48 kHz.
    const double frames = seconds * (rate_ ? rate_ : kSampleRate);
    return frames >= UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(std::llround(frames));
}

void RingBuffer::startRewind() {
    reversed_ = {};
    reversing_ = true;
    worldLimit_ = worldLeft_ = UINT32_MAX;
    readPos_ = writePos_;
    rewindAvail_ = avail_;
    fadeInDone_ = 0;
    resumeFade_ = 0;
}

void RingBuffer::startRewind(double historySeconds) {
    startRewind();
    worldLimit_ = worldLeft_ = framesFor(historySeconds);
    // The existing fade-out now ends on the last reachable world frame, even
    // when the PCM ring still contains older audio.
    rewindAvail_ = std::min(avail_, worldLimit_);
}

uint32_t RingBuffer::pullReversedFloat(float* out, uint32_t frames) {
    // Existing per-channel lock already covers these counts. Never log from here.
    ++reversed_.calls;
    reversed_.requested += frames;
    const uint32_t inside = std::min(frames, worldLeft_);
    worldLeft_ -= inside;
    reversed_.held += frames - inside;
    const uint32_t produced = std::min(inside, rewindAvail_);
    for (uint32_t f = 0; f < produced; f++) {
        float* dst = out + static_cast<size_t>(f) * channels_;
        readPos_--;
        rewindAvail_--;
        const uint32_t idx = static_cast<uint32_t>(readPos_ % capFrames_);
        const float* src = data_.data() + static_cast<size_t>(idx) * channels_;
        float gain = 1.0f;
        if (fadeInDone_ < kFadeFrames) gain = std::min(gain, static_cast<float>(fadeInDone_) / kFadeFrames);
        if (rewindAvail_ < kFadeFrames) gain = std::min(gain, static_cast<float>(rewindAvail_) / kFadeFrames);
        fadeInDone_++;
        for (uint32_t c = 0; c < channels_; c++) dst[c] = src[c] * gain;
    }
    if (produced < frames) {
        // Includes new mono output channels with no pre-rewind samples.
        const size_t width = channels_ ? channels_ : 1;
        memset(out + produced * width, 0, (frames - produced) * width * sizeof(float));
    }
    reversed_.pulled += produced;
    return produced;
}

void RingBuffer::stopRewind() {
    commit(static_cast<uint32_t>(reversed_.pulled));
}

void RingBuffer::stopRewind(double backSeconds) {
    commit(framesFor(backSeconds));
}

void RingBuffer::commit(uint32_t frames) {
    if (!reversing_) return;
    // writePos_ and avail_ stayed at the press snapshot. Cut the same span as
    // the world even if the output callback led or lagged the simulation.
    const uint32_t cut = std::min(frames, std::min(avail_, worldLimit_));
    writePos_ -= cut;
    avail_ -= cut;
    readPos_ = writePos_;
    rewindAvail_ = worldLeft_ = 0;
    reversing_ = false;
    resumeFade_ = kFadeFrames;
}

void RingBuffer::applyResumeFade(float* samples, uint32_t frames) {
    if (!resumeFade_ || !channels_) return;
    for (uint32_t f = 0; f < frames && resumeFade_ > 0; f++) {
        const float gain = 1.0f - static_cast<float>(resumeFade_) / kFadeFrames;
        resumeFade_--;
        float* dst = samples + static_cast<size_t>(f) * channels_;
        for (uint32_t c = 0; c < channels_; c++) dst[c] *= gain;
    }
}

bool install(HMODULE module) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return false;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kCopyChannel + 16) return false;
    g_game = reinterpret_cast<uintptr_t>(game);
    for (uint32_t c = 0; c < kMaxChannels; c++) {
        g_tracks[0][c].ring.init(kSampleRate, 1, kRingSeconds);
    }
    g_seenChannels.store(0, std::memory_order_relaxed);
    return hookInstall(module, game + kCopyChannel, reinterpret_cast<void*>(&onCopyChannel),
                       reinterpret_cast<void**>(&g_copyChannel), kCopyPrologue, 12) > 0;
}

void startRewind(double historySeconds) {
    if (!g_copyChannel) return;
    eachTrack([historySeconds](RingBuffer& r) { r.startRewind(historySeconds); });
    g_rewinding.store(true, std::memory_order_release);
}

ReverseTally stopRewind(double backSeconds) {
    ReverseTally total{};
    if (!g_copyChannel) return total;
    const bool was = g_rewinding.exchange(false, std::memory_order_acq_rel);
    if (was) eachTrack([&total, backSeconds](RingBuffer& r) {
        total.add(r.reversed());
        r.stopRewind(backSeconds);
    });
    return total;
}

void clear() {
    if (!g_copyChannel) return;
    eachTrack([](RingBuffer& r) { r.clear(); });
}

Stats stats() {
    Stats s{};
    s.sampleRate = static_cast<int>(kSampleRate);
    s.channels = static_cast<int>(g_seenChannels.load(std::memory_order_relaxed));
    s.bitsPerSample = 32;
    g_tracks[0][0].lock.lock();
    s.secondsRecorded = g_tracks[0][0].ring.recordedSeconds();
    g_tracks[0][0].lock.unlock();
    for (const auto& stream : g_streams) s.streams += stream.load() != nullptr;
    s.callbacks = g_callbacks.exchange(0);
    return s;
}

}  // namespace audio
