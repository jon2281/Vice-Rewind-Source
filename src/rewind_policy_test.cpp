#include "rewind_policy.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::printf("failed line %d\n",__LINE__);std::exit(1);}}while(0)
int main(){
    vice_policy::Work w;
    CHECK(w.stride(140*140,false,80,130)==3);
    w.add(21,4,true);
    CHECK(!w.busy && w.count==0 && w.release==21);
    w.add(19.15,18,false);w.add(4,3,false);
    CHECK(!w.busy);
    w.add(6,2,false);
    CHECK(w.busy && w.slow==1 && w.count==3);
    CHECK(w.stride(140*140,false,80,130)==4 && w.stride(110*110,false,80,130)==3);
    CHECK(w.stride(70*70,false,80,130)==1 && w.stride(140*140,true,80,130)==1);
    for(int i=0;i<20;++i) w.add(2,1,false);
    CHECK(!w.busy && w.reduced==20 && w.worst==19.15);
    vice_policy::RescueHint r;
    CHECK(!r.sample(1,110,90) && !r.sample(2,110,0));
    CHECK(r.sample(3,110,42) && r.show(3.4));
    CHECK(!r.sample(4,110,39) && !r.show(5.2));
    r.branch(1);
    CHECK(!r.show(1.1) && !r.sample(1.1,110,20));
    CHECK(r.sample(5,110,25));
    std::puts("PASS load thresholds, full priority near player, recovery, live injury hint");
}