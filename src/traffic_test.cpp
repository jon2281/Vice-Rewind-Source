#include "traffic_queue.h"
#include "traffic_restore.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>

int main() {
    using namespace traffic_queue;
    Queue cars, drivers;
    Retry a, b, d;
    cars.begin(a);
    assert(cars.pending == 1 && cars.finish(a, false, 1.0));
    assert(cars.open(1.0) && !a.ready(1.1) && b.ready(1.1));
    cars.begin(b);
    assert(!cars.finish(b, true, 1.1));
    assert(a.ready(1.21));
    cars.begin(a);
    assert(!cars.finish(a, true, 1.3));
    assert(cars.recovered == 1 && cars.retries == 1 && cars.pending == 0);
    drivers.begin(d);
    assert(drivers.finish(d, false, 2.0));
    drivers.begin(d);
    assert(!drivers.finish(d, false, 2.3));  // no third attempt
    assert(drivers.retries == 1 && drivers.recovered == 0);
    Queue full;
    for (unsigned k=1; k<=12; ++k) {
        Retry r;
        assert(full.open(k));
        full.begin(r);
        full.finish(r, false, k);
        if (k % 4 == 0) assert(!full.open(k+0.1));
    }
    assert(!full.open(50) && cars.open(50) && drivers.open(50));
    full={};
    assert(full.open(0) && full.failures == 0);
    assert(driverModel(42, true, {1,2}, 1)==42);
    assert(driverModel(0, true, {1,2}, 3)==2);
    assert(driverModel(0, false, {1,2}, 1)==0);
    assert(driverModel(0, true, {}, 3)==0);
    assert(refresh(false, true, true, 0.5));
    assert(!refresh(false, false, false, 0.1));
    assert(refresh(true, false, true, 0.6));
    assert(!refresh(true, true, true, 0.6));
    // A front insertion used to shift every old actor, potentially missing
    // every update of a distant moving car. Verify the phase stays constant.
    for (unsigned stride=1; stride<=4; ++stride) {
        for (unsigned phase=0; phase<24; ++phase) {
            unsigned visited=0, previous=0;
            for(unsigned f=1; f<=480; ++f) {
                assert(traffic_restore::due(f,phase,stride,true));
                if (!traffic_restore::due(f,phase,stride,false)) continue;
                assert(f-previous<=stride);
                previous=f;
                ++visited;
            }
            assert(visited==480/stride);
        }
    }
    traffic_restore::Stage stage;
    int shownCars=0, shownDrivers=0;
    auto show=[&](){return stage.place([&](){++shownCars;},[&](){++shownDrivers;});};
    assert(!show() && !stage.addDriver() && !stage.hidden);
    assert(stage.begin() && !stage.begin() && stage.addDriver() && !stage.addDriver());
    assert(!shownCars && !shownDrivers);
    assert(!stage.ready(true,false) && !stage.ready(false,true) && !stage.failed());
    assert(stage.ready(false,false));
    auto stuck=stage;
    assert(!stuck.ready(false,true) && !stuck.ready(false,true) && stuck.failed());
    assert(!traffic_restore::Stage::atTarget(1600.f));
    assert(!traffic_restore::Stage::atTarget(NAN));
    assert(traffic_restore::Stage::atTarget(.02f));
    assert(show() && !show() && shownCars==1 && shownDrivers==1);
    assert(stage.begin() && show() && !stage.addDriver() && !show());
    assert(shownCars==2 && shownDrivers==1);
    traffic_restore::Observations seen;
    seen.step(4,4.3f);seen.step(4.3f,6);
    assert(!seen.drift(2.09f,2) && seen.drift(-38,2));
    assert(seen.maxStep>1.6f && seen.steps==1 && seen.checked==2 &&
           seen.mismatches==1 && seen.maxError==40);
    // Synthetic mixed result set with the same request counts as the drive.
    // These are scheduling conditions, not a replay of the game's traffic.
    Queue mixed;
    double t=0;
    for(unsigned k=0;k<51;++k) {
        Retry r;
        assert(mixed.open(t));mixed.begin(r);assert(!mixed.finish(r,true,t));t+=.1;
    }
    assert(mixed.limit()==20);
    for (unsigned k=0;k<6;++k) {
        Retry r;
        for (unsigned n=0;n<2;++n) {
            assert(mixed.open(t) && r.ready(t));
            mixed.begin(r);
            assert(mixed.finish(r,false,t)==(n==0));
            t+=1.1;
        }
    }
    assert(mixed.failures==12 && mixed.successes==51 && mixed.retries==6);
    assert(mixed.open(t));
    Retry good;
    mixed.begin(good);
    assert(!mixed.open(t)); // one recovery probe when refusals are sustained
    assert(!mixed.finish(good,true,t) && mixed.open(t));
    for(unsigned k=0;k<8;++k) {
        Retry bad;
        t+=1.1;
        assert(mixed.open(t));mixed.begin(bad);
        assert(!mixed.finish(bad,false,t,false) && !bad.after);
    }
    assert(mixed.failures==20 && !mixed.open(9999));
    Queue capped;
    for(unsigned i=0;i<4;++i){Retry r;assert(capped.open(1));capped.begin(r);}
    assert(!capped.open(1));
    struct Entry{double to;Retry carTry;bool wantsDriver;bool valid;};
    std::array<Entry,5> pending{{
        {10,{1},true,true},{10,{},false,true},{9.1,{},true,true},
        {9.95,{},true,false},{9.8,{},true,true}
    }};
    const auto best=[&](){return traffic_restore::best(pending.begin(),pending.end(),10.0,
                                          [](const Entry& e){return e.valid;});};
    assert(best()==pending.begin()+4);
    pending[4].valid=false;
    assert(best()==pending.begin()+1);
    pending[1].valid=false;
    assert(best()==pending.begin()); // due now outranks future work
    pending[0].valid=false;
    assert(best()==pending.begin()+2);
    pending[2].valid=false;
    assert(best()==pending.end());
    puts("PASS stable traffic cadence, first placement, early/late driver, height checks, bounded mixed failures and priority");
    puts("traffic_queue: ok");
}
