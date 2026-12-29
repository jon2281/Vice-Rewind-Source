#include "voice_trace.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) {std::printf("Failed line %d\n",__LINE__);std::exit(1);} } while(0)
int main(){
    using namespace vice_voice;
    Trace s;
    CHECK(s.due(0) && !s.read(0,1).targetKnown);
    for(int i=0;i<=200;i++){
        double t=i*.125;
        CHECK(s.due(t));
        unsigned bits=(i==80?nearbyAmbient:0u)|(i==101?participant|nearbyScript:0u)|(i==200?lead:0u);
        s.add(t,bits);
        CHECK(!s.due(t+.1));
    }
    const auto w=s.read(10.08,25);
    CHECK(w.start==lead && w.target==nearbyAmbient && w.targetKnown);
    CHECK(w.crossed==(lead|nearbyAmbient|participant|nearbyScript));
    CHECK(s.read(12.61,25).crossed==(participant|nearbyScript|lead));
    CHECK(s.read(13,25).crossed==lead);
    s.cut(10.08);
    s.add(10.13,0);
    CHECK(s.read(10,10.14).crossed==nearbyAmbient);
    CHECK(s.read(10.14,10.14).targetKnown && s.read(10.14,10.14).target==0);
    s.clear();
    CHECK(!s.read(5,5).targetKnown);
    s.add(1,nearbyOther);
    CHECK(!s.read(1.6,2).targetKnown);
    s.add(.5,0);
    CHECK(s.read(.5,2).crossed==0);
    PressHint p;
    CHECK(!p.step(false,true,true,.12) && !p.step(false,true,true,.12));
    CHECK(p.step(false,true,true,.1));
    CHECK(!p.step(false,true,true,5));
    CHECK(!p.step(false,false,false,.1));
    CHECK(p.step(true,false,false,0) && !p.step(true,false,false,.1));
    p={};
    CHECK(!p.step(false,true,false,.4) && !p.step(false,true,true,1));
    CHECK(!p.step(false,false,false,.1) && p.step(false,true,true,.4));
    CHECK(!warn(participant|nearbyAmbient) && warn(lead) && warn(nearbyScript));
    s.clear();
    s.add(10,nearbyScript); s.cut(10);
    CHECK(s.due(10.04));
    s.add(10.04,nearbyAmbient);
    CHECK(s.read(10,11).targetKnown && s.read(10,11).target==nearbyAmbient);
    CHECK(!s.read(9.8,11).targetKnown);
    CHECK(!limit(.002,0) && limit(.0,0));
    std::puts("PASS rolling voice hints, old branch discarded, held key, dual shoulders, limit");
}