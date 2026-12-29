#include <initializer_list>
#include "recovery.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %d\n",__LINE__);std::exit(1);}}while(0)
using namespace vice_recovery;
int main(){
    CHECK(leadKey(0x072b3ff4u)==jason && leadKey(0xd058819fu)==lucia && leadKey(3)==0);
    Profile a{jason,0,7,0}, b{jason,-12,5,0}, c{lucia,-12,5,0};
    CHECK(plan(a,b,b,.05,true)==Action::restore);
    CHECK(plan(a,b,b,.05,false)==Action::observe);
    CHECK(plan(a,b,a,.01,true)==Action::unchanged);
    CHECK(plan(a,c,c,.01,true)==Action::skip && plan(a,b,c,.1,true)==Action::skip);
    CHECK(plan(a,b,{jason,-13,5,0},.1,true)==Action::conflict);
    CHECK(plan(a,b,b,.31,true)==Action::skip && plan(a,b,b,-.01,true)==Action::skip);
    CHECK(plan(a,b,{},.01,true)==Action::skip);
    for(Profile bad: {Profile{},Profile{jason,11,7,0},Profile{jason,-101,2,0},
        Profile{jason,0,7,3},Profile{jason,0,0,0},Profile{jason,-44,5,0},Profile{jason,std::numeric_limits<float>::quiet_NaN(),7,0}}){
        CHECK(!bad.valid());
        CHECK(plan(b,a,bad,.1,true)==Action::skip && plan(bad,b,b,.1,true)==Action::skip);
    }
    using R=Verification::Result;
    Verification v;
    v.begin(a,3);CHECK(v.check(3.99,b)==R::none && v.check(4,a)==R::matched);
    CHECK(v.check(4,b)==R::none);
    v.begin(a,3);CHECK(v.check(4,b)==R::different);
    v.begin(a,3);CHECK(v.check(4,c)==R::expired);
    v.begin(a,3);CHECK(v.check(5,a)==R::expired);
    v.begin(a,3);v.reset();CHECK(v.check(4,a)==R::none);
    ShoulderHold hold;
    CHECK(hold.update(true,.1)==0);
    CHECK(hold.update(false,.01)==0);
    CHECK(hold.update(true,.1)==0);
    CHECK(hold.update(true,.075)<.1);
    CHECK(hold.update(true,.030)>=.1);
    CHECK(hold.update(false,.1)==0);
    CHECK(hold.update(true,.1)==0);
    hold={};
    CHECK(hold.update(true,.1)==0);
    CHECK(holdThreshold(false,true,.30)==.30 && holdThreshold(true,false,.30)==.30);
    CHECK(holdThreshold(true,true,.30)==.10);
    CHECK(boundaryText(Boundary::dead)[0] && boundaryText(Boundary::clear)[0]==0);
    std::puts("PASS per-lead score, hard boundaries, invalid tier and condition, conflict and readback");
}