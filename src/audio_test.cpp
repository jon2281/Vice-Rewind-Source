// Offline unit test for the audio reverse ring buffer (audio.cpp).
#include "audio.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x) ((x) ? void() : (printf("FAILED line %d: %s\n", __LINE__, #x), exit(1)))

extern "C" uint32_t getGameVersion() { return 0; }
extern "C" void* getGameImage(size_t*) { return nullptr; }
extern "C" int hookInstall(HMODULE, void*, void*, void**, const void*, int) { return 0; }

static void longHold() {
    constexpr uint32_t rate = 48000, block = 480, limit = 720144;  // 15.003 s
    std::vector<float> pcm(16 * rate, 1.0f);
    std::vector<float> out(25 * rate, -1.0f);
    audio::RingBuffer rb;
    rb.init(rate, 1);
    rb.pushFloat(pcm.data(), 16 * rate);
    rb.startRewind(15.003);
    for (uint32_t i = 0; i < 2500; ++i) {
        rb.pullReversedFloat(out.data() + i * block, block);
        if (i == 1642) {  // Reproduce 16.43 seconds on the button.
            auto stereo = rb.reversed();
            stereo.add(rb.reversed());
            CHECK(stereo.requested == 2 * 788640 && stereo.pulled == 2 * limit);
            CHECK(stereo.held == 2 * 68496 && stereo.requested == stereo.pulled + stereo.held);
        }
    }
    CHECK(rb.reversed().pulled == limit && rb.reversed().held == 25 * rate - limit);
    CHECK(out[limit - 257] == 1.0f);
    for (uint32_t n = 0; n < 256; ++n) CHECK(out[limit - 1 - n] == n / 256.0f);
    for (size_t i = limit; i < out.size(); ++i) CHECK(out[i] == 0.0f);
    rb.stopRewind(15.003);
    CHECK(!rb.reversing() && std::fabs(rb.recordedSeconds() - 0.997) < 1e-9);
    rb.applyResumeFade(pcm.data(), block);
    CHECK(pcm[0] == 0.0f && pcm[255] == 255.0f / 256.0f && pcm[256] == 1.0f);
}

static void committedTime() {
    audio::RingBuffer rb;
    rb.init(1000, 1, 1.0);
    std::vector<float> pcm(1000), out(1000);
    for (uint32_t i = 0; i < 1000; ++i) pcm[i] = static_cast<float>(i);
    rb.pushFloat(pcm.data(), 1000);
    rb.startRewind(0.8);
    CHECK(rb.pullReversedFloat(out.data(), 450) == 450);
    rb.pushFloat(pcm.data(), 100);  // No live mutations during reverse.
    rb.stopRewind(0.35);  // Render led world time.
    CHECK(rb.recordedSeconds() == 0.65);
    rb.startRewind(0.65);
    CHECK(rb.pullReversedFloat(out.data(), 310) == 310 && out[300] == 349.0f);
    rb.stopRewind(0.40);  // Render lagged world time.
    CHECK(rb.recordedSeconds() == 0.25);
    rb.startRewind(0.4);
    CHECK(rb.pullReversedFloat(out.data(), 500) == 250);
    auto t = rb.reversed();
    CHECK(t.held == 100 && t.requested - t.pulled - t.held == 150);
    rb.stopRewind(-1.0);
    CHECK(rb.recordedSeconds() == 0.25);
    rb.startRewind(0.0);
    CHECK(rb.pullReversedFloat(out.data(), 300) == 0 && rb.reversed().held == 300);
    rb.stopRewind(0.2);
    CHECK(rb.recordedSeconds() == 0.25);
    rb.startRewind(0.10);
    rb.stopRewind(0.4);  // Never consume more than available world history.
    CHECK(rb.recordedSeconds() == 0.15);
    rb.startRewind(0.5);
    rb.stopRewind(0.5);  // Never consume more than available audio history.
    CHECK(rb.recordedSeconds() == 0.0);

    audio::RingBuffer fresh;
    fresh.startRewind(0.005);
    fresh.pullReversedFloat(pcm.data(), 480);
    CHECK(fresh.reversed().held == 240 && fresh.reversed().pulled == 0);
    for (uint32_t i = 0; i < 480; ++i) CHECK(pcm[i] == 0.0f);
    fresh.clear();
    CHECK(!fresh.reversing());
}

int main() {
    longHold();
    committedTime();
    audio::RingBuffer rb;
    rb.init(1000, 2, 1.0);  // 1000 frames capacity, stereo
    // Push 800 frames with distinct L/R ramps (L = frame index, R = -frame index).
    std::vector<float> in(800 * 2);
    for (int f = 0; f < 800; f++) {
        in[f * 2 + 0] = static_cast<float>(f);
        in[f * 2 + 1] = -static_cast<float>(f);
    }
    rb.pushFloat(in.data(), 800);
    CHECK(std::fabs(rb.recordedSeconds() - 0.8) < 0.001);

    // Rewind 500 frames: frame 799 -> 300 in reverse order (past the 256-frame fade-in, exact values match).
    rb.startRewind();
    std::vector<float> out(500 * 2, 0.0f);
    const uint32_t got = rb.pullReversedFloat(out.data(), 500);
    CHECK(got == 500);
    // First frame has fade-in gain 0; frame 300 of pull corresponds to original frame 499 (gain 1.0, well above tail fade).
    CHECK(std::fabs(out[0]) < 1e-4f);
    CHECK(std::fabs(out[300 * 2 + 0] - 499.0f) < 0.01f);
    CHECK(std::fabs(out[300 * 2 + 1] + 499.0f) < 0.01f);

    // Stop rewind: undone future (frames 300..799) must be discarded, leaving 300 frames recorded (0.3 s).
    rb.stopRewind();
    CHECK(std::fabs(rb.recordedSeconds() - 0.3) < 0.001);
    CHECK(rb.resumeFadeLeft() == 256);

    // Resume fade smoothly ramps 0 -> 1 over 256 frames.
    std::vector<float> live(300 * 2, 1.0f);
    rb.applyResumeFade(live.data(), 300);
    CHECK(live[0] < 0.01f && live[256 * 2] > 0.99f && rb.resumeFadeLeft() == 0);

    // Overflow past capacity (push 1500 frames into 1000-frame ring) wraps cleanly and keeps the newest 1000 frames.
    rb.clear();
    std::vector<float> big(1500 * 2);
    for (int f = 0; f < 1500; f++) big[f * 2] = static_cast<float>(f), big[f * 2 + 1] = 1.0f;
    rb.pushFloat(big.data(), 1500);
    CHECK(std::fabs(rb.recordedSeconds() - 1.0) < 0.001);
    rb.startRewind();
    std::vector<float> tail(400 * 2);
    CHECK(rb.pullReversedFloat(tail.data(), 400) == 400);
    // Frame 300 of pull = original frame 1499 - 300 = 1199.
    CHECK(std::fabs(tail[300 * 2] - 1199.0f) < 0.01f);
    // A short history adds padding. Report the requested and actual frame counts separately.
    CHECK(rb.pullReversedFloat(tail.data(), 400) == 400);
    CHECK(rb.pullReversedFloat(tail.data(), 400) == 200);
    rb.stopRewind();
    auto total = rb.reversed();
    CHECK(total.calls == 3 && total.pulled == 1000 && total.requested == 1200);
    rb.startRewind();
    CHECK(rb.reversed().calls == 0 && rb.reversed().pulled == 0 && rb.reversed().requested == 0);
    CHECK(rb.pullReversedFloat(tail.data(), 400) == 0);
    total.add(rb.reversed());
    CHECK(total.calls == 4 && total.pulled == 1000 && total.requested == 1600);
    CHECK(audio::stopRewind().calls == 0);

    // Two streams with the same channel numbers never share a place.
    std::atomic<void*> known[audio::kMaxStreams] = {};
    int s[audio::kMaxStreams + 1];
    CHECK(audio::streamSlot(known, &s[0]) == 0 && audio::streamSlot(known, &s[1]) == 1 && audio::streamSlot(known, &s[0]) == 0);
    CHECK(audio::streamSlot(known, &s[2]) == 2 && audio::streamSlot(known, &s[3]) == 3 && audio::streamSlot(known, &s[4]) == -1);

    puts("audio: ok");
    return 0;
}
