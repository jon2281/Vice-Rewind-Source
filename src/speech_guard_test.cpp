#include "speech_guard.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) {std::printf("Failed line %d\n",__LINE__);std::exit(1);} } while(0)
int main() {
    using namespace speech_guard;
    Sample<int> prior;
    prior.time = 5;
    prior.add(1,true,false,21);
    prior.add(2,true,true,0);
    prior.add(3,false,true,23);
    prior.add(4,false,false,24);
    prior.add(1,true,true,30);
    CHECK(prior.count==3 && prior.find(1)->context==21);
    CHECK(!prior.find(4) && !prior.find(3)->context && !prior.find(2)->context);
    Check<int> watch;
    watch.begin(prior);
    CHECK(watch.eligible==1 && !watch.matches);
    Sample<int> after;
    after.add(5,true,false,21);
    after.add(1,true,false,30);
    after.add(2,true,false,0);
    after.add(3,true,true,23);
    watch.observe(after);
    CHECK(!watch.matches);
    after={};
    after.add(1,false,true,21);
    watch.observe(after);
    CHECK(!watch.matches);
    after={};
    after.add(1,true,true,21);
    watch.observe(after);
    watch.observe(after);
    CHECK(watch.matches==1);
    watch.begin({});
    CHECK(!watch.matches && !watch.eligible);

    History<int> history;
    history.add(prior);
    after.time=5.125;
    history.add(after);
    CHECK(history.at(4.999).count==0 && history.at(5.12).count==3);
    CHECK(history.at(5.13).count==1 && history.at(5.4).count==0);
    history.cut(5.125);
    CHECK(history.at(5.13).count==3);
    for(int i=0;i<200;++i) {
        prior.time=8+i*.125;
        history.add(prior);
    }
    CHECK(!history.at(8).count && history.at(32.875).count==3);
    history.cut(32.875);
    CHECK(history.at(32.875).time==32.75);
    history.add(after);
    CHECK(!history.at(32.875).count && history.at(5.125).count==1);
    history.clear();
    CHECK(!history.at(5.125).count);

    Probe<int> probe;
    int calls=0;
    const auto read=[&](int id) { ++calls; return id==1; };
    CHECK(!probe.protect(8,false,read) && !calls);
    CHECK(probe.protect(1,true,read) && probe.protect(1,true,read) && calls==1);
    for(int n=2;n<=6;++n) CHECK(!probe.protect(n,true,read));
    CHECK(probe.protect(7,true,read) && calls==6);
    CHECK(!probe.protect(9,false,read) && calls==6);
    std::puts("PASS speech guard, identity, context, silence, bounds and branch reset");
}
