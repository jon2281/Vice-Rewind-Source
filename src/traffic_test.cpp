#include "traffic_queue.h"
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
    puts("traffic_queue: ok");
}
