// Offline. No audio sessions, player, game or Windows objects are touched.
#include "../src/spotify_capture.hpp"
#include <cassert>
#include <cstdio>

int main()
{
    fm::SpotifyCaptureScale scale;
    constexpr float q = fm::kSpotifyQuietVolume;
    assert(scale.divisor(q, 0.8f*q, 480) == q);
    assert(scale.divisor(q, 1.5f*q, 480) == q);
    assert(scale.divisor(q, 0.8f, 480) == 1.f);
    for (int n=0; n<24; ++n) assert(scale.divisor(q, 0.5f*q, 480) == 1.f);
    assert(scale.divisor(q, 0.5f*q, 480) == q);
    for (int n=0; n<100; ++n) assert(scale.divisor(q, 0.3f, 480) == 1.f);
    assert(scale.divisor(0.f, 0.f, 480) == 1.f);
    puts("PASS capture mixer transitions, normal recovery, full-level packets and invalid divisor");

    assert(!fm::retain_native_volume(false, false, false, true));  // no new lease while paused
    assert(fm::retain_native_volume(false, true, true, true));    // active native player
    assert(fm::retain_native_volume(true, false, false, true));  // automatic pause
    assert(!fm::retain_native_volume(true, false, false, false)); // left Custom
    assert(!fm::retain_native_volume(true, true, false, true));  // switched to Direct

    fm::SpotifyResumeLevel level;
    for (double rms : {0.02, 0.05, 0.16, 0.32, 0.8}) {
        level.begin(false);
        assert(level.position == 0 && level.gain == 1.0);
        for (int n = 0; n < 2200; ++n) {
            level.observe(rms * rms, 480, true, 0.16);
            if (n < 21) for (int j = 0; j < 480; ++j) level.next(true);
        }
        const auto learned = level.gain;
        assert(std::abs(learned - std::clamp(0.16/rms, 0.5, 16.0)) < 0.0001);
        for (int rep = 0; rep < 10; ++rep) {
            level.begin(true);
            assert(level.gain == learned);
            const auto before = level.mean_square;
            level.observe(9.0, 480, false, 0.16);
            level.observe(NAN, 480, true, 0.16);
            assert(level.mean_square == before && level.gain == learned);
            for (int j = 0; j < 10000; ++j) assert(level.next(false) == 0.f);
            float last = 0.f;
            for (unsigned f = 0; f < level.ramp_frames; ++f) {
                if (f % 480 == 0) level.observe(rms * rms, 480, true, 0.16);
                const float amp = level.next(true);
                if (!f) assert(amp == 0.f);
                assert(amp >= last && amp <= 1.f && level.gain * amp <= learned);
                if (f == level.ramp_frames / 2) assert(amp == 0.5f);
                last = amp;
            }
            assert(level.next(true) == 1.f);
        }
    }
    puts("PASS native lease, 50 pause returns, silence, 200 ms ramp, retained loudness and player change");

    for (double previous : {0.01, 0.02, 0.04, 0.08}) {
        for (unsigned packet : {240u,480u,960u}) {
            level.begin(false);
            level.mean_square = previous * previous;
            level.gain = 0.16 / previous;
            level.begin(true);
            level.observe(0.9, packet, false, 0.16);
            level.observe(0.0, packet, true, 0.16);
            assert(level.lead_frames == 0);
            for (unsigned t=0; t<48000; t+=packet) {
                level.observe(0.16*0.16, packet, true, 0.16);
                for (unsigned i=0; i<packet; ++i) {
                    float f = level.next(true);
                    assert(f*level.gain<=1.0001);
                }
            }
            assert(std::abs(level.gain-1.0)<0.0001);
            level.begin(false);
            assert(level.lead_frames==0 && level.inherited==1.0);
        }
    }
    puts("PASS 12 quiet-to-loud transitions and clean gain reset");

    using Watch = fm::SpotifyCaptureWatch;
    using Reason = Watch::Failure;
    Watch w;
    for (unsigned ms = 10; ms <= 24000; ms += 10)
        w.update(ms, true, true, false, ms, true);
    assert(!w.failed());
    w.update(29999, true, true, false, 24000, true);
    assert(!w.failed());
    w.update(30000, true, true, false, 24000, true);
    assert(w.reason == Reason::silent);
    w.update(30100, true, true, false, 30100, true);
    assert(w.reason == Reason::silent); // no rapid flipping after a late callback
    w = {};
    w.update(31000, true, true, false, 31000, false);
    w.update(36999, true, true, false, 36999, false);
    assert(!w.failed());
    w.update(37000, true, true, false, 37000, false);
    assert(w.reason == Reason::no_reader);
    w = {};
    w.update(38000, true, true, false, 38000, true);
    w.update(39000, true, false, false, 38000, false);
    w.update(99000, true, false, false, 38000, false);
    w.update(100000, true, true, false, 38000, false);
    w.update(105999, true, true, false, 105990, true);
    assert(!w.failed()); // resume after a long pause has its own startup grace
    w.update(106000, true, true, true, 105990, true);
    assert(w.reason == Reason::device);
    w = {};
    w.update(107000, false, true, false, 0, false);
    assert(w.reason == Reason::browser);
    // An active player can vanish from the Windows session list during
    // skip. The incoming player has not yet produced its first PCM packet.
    for (unsigned gap : {300u,4900u,6200u,34000u}) {
        w={}; w.update(1000,true,true,false,1000,true);
        w.update(2120,true,true,false,1000,true);
        w.session_absent();
        const unsigned back=2120+gap;
        w.update(back,true,true,false,1000,false);
        w.update(back+300,true,true,false,back+289,true);
        assert(!w.failed());
        w.update(back+6288,true,true,false,back+289,true);
        assert(!w.failed());
        w.update(back+6289,true,true,false,back+289,true);
        assert(w.reason==Reason::silent);
        w.session_absent();
        w.update(back+6300,true,true,false,back+6300,true);
        assert(w.reason==Reason::silent); // no flips after real failure
    }
    w={}; w.update(500,true,true,false,500,true); w.session_absent();
    w.update(10000,true,true,false,500,false);
    w.update(15999,true,true,false,500,false); assert(!w.failed());
    w.update(16000,true,true,false,500,false); assert(w.reason==Reason::silent);
    w={}; w.update(500,true,true,false,500,true); w.session_absent();
    w.update(10000,true,true,false,10000,false);
    w.update(16000,true,true,false,16000,false); assert(w.reason==Reason::no_reader);
    w={}; w.session_absent(); w.update(30000,true,true,true,30000,true);
    assert(w.reason==Reason::device);
    w={}; w.session_absent(); w.update(30000,false,true,false,30000,true);
    assert(w.reason==Reason::browser);
    puts("PASS skip across missing session, stale PCM, real silence and reader failures, latched Direct and device errors");
    puts("PASS native PCM, missing Custom reader, stall grace, latched fallback, manual pause, device and web fallback");
}
