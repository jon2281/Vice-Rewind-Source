#include "../src/tenet_receipt.hpp"
// Offline tests only. No player, mixer, WinRT, or game connections.
#include "../src/tenet_media.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

int main() {
    {
        struct Mock {
            int mode;
            explicit operator bool() const { return mode!=0; }
            const wchar_t* SourceAppUserModelId() const {
                if(mode==1)throw 1;
                return mode==2 ? L"" : L"RadioWeb";
            }
        };
        std::wstring id=L"stale";
        using fm::tenet_media::read_identity;
        assert(!read_identity(Mock{0},id) && id.empty());
        assert(read_identity(Mock{3},id) && id==L"RadioWeb");
        assert(!read_identity(Mock{1},id) && id.empty());
        assert(!read_identity(Mock{2},id) && id.empty());
    }
    // Receipt recovery applies to one genuinely absent RadioWeb observation.
    {
        using namespace fm::tenet_media;
        Request r{};
        r.web=true; r.generation=12; r.activation=65; r.song=5;
        r.serial=117; r.duration=211; r.destination=45321; r.position=52; r.sample=9990;
        Verification v{r,10000};
        Gap g;
        auto stable=[&]{ return g.current(v,10060,12,65,5,true); };
        assert(stable());
        assert(!g.current(v,10060,12,65,5,false));
        assert(!g.current(v,10060,13,65,5,true));
        assert(!g.current(v,10060,12,129,5,true));
        assert(!g.current(v,10060,12,65,6,true));
        assert(!g.current(v,10451,12,65,5,true));
        assert(!g.current(v,9999,12,65,5,true));
        v.original.web=false; assert(!stable()); v.original.web=true;
        v.original.serial=0; assert(!stable()); v.original.serial=117;
        v.sent=0; assert(!stable()); v.sent=10000;
        for (auto state : {Lookup::unknown,Lookup::invalid,Lookup::ambiguous,Lookup::selected})
            assert(!g.begin(state,v,10060,stable()));
        assert(!g.begin(Lookup::absent,v,10351,true));
        assert(!g.begin(Lookup::absent,v,10060,false));
        assert(g.begin(Lookup::absent,v,10060,stable()));
        assert(!g.begin(Lookup::absent,v,10080,stable()));
        assert(!g.same_track(v,false,true,true,211));
        assert(!g.same_track(v,true,false,true,211));
        assert(!g.same_track(v,true,true,false,211));
        assert(!g.same_track(v,true,true,true,212));
        assert(g.same_track(v,true,true,true,211));
        // Reappearance alone is never a receipt. Require an actual timeline shift.
        assert(v.check(10080,12,5,true,45.401,211,true)==Result::waiting);
        assert(v.check(10200,12,5,true,52.21,211,true)==Result::waiting);
        assert(v.check(10200,12,5,true,45.521,211,true)==Result::verified);
        assert(v.check(10200,13,5,true,45.521,211,true)==Result::unconfirmed);
        // A later ordinary poll after a gap must still check duration.
        assert(v.check(10300,12,5,true,45.621,182,true)==Result::unconfirmed);
        assert(v.check(10300,12,5,true,45.621,0,true)==Result::unconfirmed);
        assert(v.check(10300,12,5,true,45.621,211.25,true)==Result::verified);
        assert(v.check(10300,12,5,true,45.621,211.251,true)==Result::unconfirmed);
        assert(v.check(10300,12,5,true,45.621,std::numeric_limits<double>::quiet_NaN(),true)==Result::unconfirmed);
    }
    {
        using namespace fm::tenet_media;
        // Simulated source time is in 100 ns units and has its own epoch.
        constexpr int64_t dispatch=134000000000000000ll;
        constexpr auto observed=dispatch+3'000'000;
        static_assert(!published_after(dispatch,dispatch-1,observed));
        static_assert(!published_after(dispatch,dispatch,observed));
        static_assert(!published_after(dispatch,observed+1,observed));
        static_assert(published_after(dispatch,dispatch+1,observed));
        static_assert(published_after(dispatch,observed,observed));
        Request r{};
        r.generation=12; r.song=5; r.sample=r.queued=10000;
        r.position=24.800; r.destination=24360; r.duration=210;
        Verification v{r,10000};
        // A pre-command sample advances to 24.670 by extrapolation alone.
        assert(r.matches(10000,24.370,210));
        assert(v.check(10300,12,5,true,24.670,210,
                       published_after(dispatch,dispatch-1'000'000,observed))==Result::waiting);
        assert(v.check(10300,12,5,true,24.670,210,
                       published_after(dispatch,observed+1,observed))==Result::waiting);
        assert(v.check(10510,12,5,true,24.870,210,true)==Result::verified);
        assert(v.check(11501,12,5,true,25.861,210,false)==Result::unconfirmed);
        assert(v.check(10510,13,5,true,24.870,210,false)==Result::unconfirmed);
        assert(v.check(10510,12,6,true,24.870,210,false)==Result::unconfirmed);
    }


    using namespace fm;
    using namespace fm::tenet_media;
    SpotifyState s{};
    s.target = 1;
    s.found = s.playing = s.desktop_app = true;
    s.song_id = 2;
    s.title = "Test";
    s.artist = "Fixture";
    s.pos_s = 75;
    s.len_s = 120;
    s.tenet_session = 3;
    s.tenet_sample_ms = 100000;
    s.tenet_web = true;
    Request q;
    auto pass = [&](const SpotifyState& cur, int to = 60000, int age = 100) {
        return prepare(q, s, cur, to, 100000 + age, 65, 3, true);
    };
    assert(pass(s));
    assert(q.matches(100300, 75.3, 120));
    assert(!q.matches(100851, 75.85, 120));   // expired
    assert(!q.matches(100099, 75.1, 120));    // clock went backwards
    assert(!q.matches(100200, 70.0, 120));    // manual scrub
    assert(!q.matches(100330, .1, 120));      // repeated identical track
    assert(!q.matches(100330, 75.3, 115));    // timeline replaced
    assert(!q.matches(100330, 75.3, std::numeric_limits<double>::infinity()));
    assert(!pass(s, -1));
    assert(!pass(s, 75000));
    assert(!pass(s, 85000));
    assert(!pass(s, 0, 651));
    auto reject = [&](auto edit) { auto curr = s; edit(curr); assert(!pass(curr)); };
    reject([](auto& a){ a.artist = "Other"; });
    reject([](auto& a){ a.title = "Other"; });
    reject([](auto& a){ a.song_id++; });
    reject([](auto& a){ a.tenet_session++; });
    reject([](auto& a){ a.tenet_web = false; });
    reject([](auto& a){ a.found = false; });
    reject([](auto& a){ a.desktop_app = false; });
    reject([](auto& a){ a.playing = false; });
    reject([](auto& a){ a.target = 4; });
    reject([](auto& a){ a.len_s = 0; });
    reject([](auto& a){ a.pos_s = std::numeric_limits<double>::quiet_NaN(); });
    assert(!prepare(q, s, s, 50000, 100010, 66, 3, true)); // currently controlling a different app
    assert(!prepare(q, s, s, 50000, 100010, 65, 4, true)); // pause, skip or source switch
    assert(!prepare(q, s, s, 50000, 100010, 65, 3, false)); // now on Spotify
    assert(q.destination == 60000);
    Verification test{q, 100300};
    assert(test.check(100350, 3, 2, true, 75.35,120,true) == Result::waiting);
    assert(test.check(100770, 3, 2, true, 75.77,120,true) == Result::waiting);
    assert(test.check(100770, 3, 2, true, 60.42,120,true) == Result::verified);
    assert(test.check(100770, 3, 2, false, 60.42,120,true) == Result::unconfirmed);
    assert(test.check(100770, 4, 2, true, 60.42,120,true) == Result::unconfirmed);
    assert(test.check(100770, 3, 3, true, 60.42,120,true) == Result::unconfirmed);
    assert(test.check(102000, 3, 2, true, 77.0,120,true) == Result::unconfirmed);
    s.tenet_web = false;
    assert(prepare(q, s, s, 0, 100020, 65, 3, false));
    assert(q.destination == 0 && !q.web);
    assert(q.matches(100400, 75.4, 120));
    puts("Tenet / media request tests passed");
}
