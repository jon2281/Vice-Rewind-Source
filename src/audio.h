// Reverses the game's live audio output during a rewind at the copy of each channel to Windows' spatial audio.
// Records a rolling 16-second PCM ring buffer on the audio render thread and plays it backwards while rewinding.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <vector>

namespace audio {

constexpr int kMaxStreams = 4;
// Which of the known streams this is, a new one taking the next free place; -1: no place left.
int streamSlot(std::atomic<void*> (&known)[kMaxStreams], void* stream);

// Count each mono game output channel separately. Counts include quiet samples
// that were in history. Held counts deliberate silence past the world limit.
// Missing audio inside that limit = requested - pulled - held.
struct ReverseTally {
    uint64_t calls = 0, requested = 0, pulled = 0, held = 0;
    void add(const ReverseTally& other) {
        calls += other.calls;
        requested += other.requested;
        pulled += other.pulled;
        held += other.held;
    }
};

// Pure PCM ring buffer exposed for offline unit testing (audio_test.cpp).
class RingBuffer {
public:
    void init(uint32_t sampleRate, uint32_t channels, double seconds = 16.0);
    void clear();
    void pushFloat(const float* samples, uint32_t frames);
    void startRewind();
    void startRewind(double historySeconds);
    bool reversing() const { return reversing_; }
    // Pulls up to FRAMES reversed frames into OUT (zero-fills once the recorded history runs out).
    // Returns the number of history frames produced, including recorded silence.
    uint32_t pullReversedFloat(float* out, uint32_t frames);
    void stopRewind();  // Legacy: commit the distance actually pulled.
    void stopRewind(double backSeconds);  // Commit world time. Negative cancels.
    ReverseTally reversed() const { return reversed_; }

    bool ready() const { return rate_ != 0; }
    uint32_t sampleRate() const { return rate_; }
    uint32_t channels() const { return channels_; }
    double recordedSeconds() const { return rate_ ? static_cast<double>(avail_) / rate_ : 0.0; }
    uint32_t resumeFadeLeft() const { return resumeFade_; }
    void applyResumeFade(float* samples, uint32_t frames);

private:
    uint32_t framesFor(double seconds) const;
    void commit(uint32_t frames);
    std::vector<float> data_;
    uint32_t rate_ = 0, channels_ = 0, capFrames_ = 0;
    uint64_t writePos_ = 0, readPos_ = 0;
    uint32_t avail_ = 0, rewindAvail_ = 0;
    uint32_t worldLimit_ = 0, worldLeft_ = 0;
    bool reversing_ = false;
    uint32_t fadeInDone_ = 0, resumeFade_ = 0;
    ReverseTally reversed_{};
};

struct Stats {
    int sampleRate = 0, channels = 0, bitsPerSample = 0;
    double secondsRecorded = 0;
    int callbacks = 0, streams = 0;
};

bool install(HMODULE module);
void startRewind(double historySeconds = 16.0);
ReverseTally stopRewind(double backSeconds = -1.0);
void clear();
Stats stats();

}  // namespace audio
