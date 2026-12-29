// Real Tenet publisher, real Vice Air reader, synthetic playback clocks only.
#include "tenet_reader.hpp"
#include "vice_air.h"
#include "tenet_media.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(e) do{ if(!(e)){std::printf("Failed at line %d: %s\n",__LINE__,#e);std::exit(1);} }while(0)
using namespace vice_tenet;
static Key web{Route::web,0,3,2,4,53};
static const Clock t=50000;
static Timeline ready(Key key=web, int history=20000) {
    Timeline tl;
    for(int i=history;i>=80;i-=80)
        CHECK(tl.tick({0,1},t-i,{key,80000-i}).action==Action::quiet);
    CHECK(tl.tick({1,9,t,t},t,{key,80000}).action==Action::start);
    return tl;
}
static Decision finish(Timeline& tl,unsigned back=5000,unsigned held=5000,Key key=web){
    return tl.tick({2,9,t,t+held,back},t+held,{key,80000+int(held)});
}
static void testRoutes(){
    for(Key k:{web, Key{Route::local,5,0,6,141,0},Key{Route::spotify,0,2,1,5,12}}){
        for(unsigned duration:{150,350,3287,5000,14999,15000,15032}){
            auto l=ready(k); auto d=finish(l,duration,duration,k);
            CHECK(d.action==Action::seek && d.target==80000-int(duration));
            CHECK(finish(l,duration,duration,k).action==Action::quiet);
        }
        auto l=ready(k); auto d=finish(l,15000,23000,k);
        CHECK(d.action==Action::seek && d.target==65000);
    }
    auto l=ready(web,2000); CHECK(finish(l).action==Action::skip);
    for(Key k:{Key{},Key{Route::spotify,0,3,2,4,53},Key{Route::web,0,3,2,5,53},
        Key{Route::web,0,3,2,4,54},Key{Route::web,0,3,3,4,53},Key{Route::web,1,3,2,4,53}}){
        l=ready(); CHECK(finish(l,5000,5000,k).action==Action::skip);
    }
    l=ready(); l.tick({1,9,t,t},t+180,{}); CHECK(finish(l).action==Action::skip);
    l=ready(); CHECK(l.tick({0,9},t+150,{}).action==Action::cancel);CHECK(finish(l).action==Action::skip);
    l=ready();CHECK(finish(l,50).action==Action::skip);
    l=ready();CHECK(finish(l,18000,18000).action==Action::skip);
    l=ready();CHECK(finish(l,1234,300).action==Action::skip);
    l=ready();CHECK(l.tick({2,9,t,t+1500,1500},t+3000,{web,83000}).action==Action::skip);
    l=ready();CHECK(l.tick({2,10,t,t+1500,1500},t+1500,{web,81500}).action==Action::skip);
    l=Timeline();CHECK(finish(l).action==Action::skip);
    l=ready(); CHECK(finish(l).target==75000);
    for(int j=700;j<=4000;j+=100)l.tick({2,9,t,t+5000,5000},t+5000+j,{web,75000+j});
    CHECK(l.tick({1,10,t+9100,t+9100},t+9100,{web,79100}).action==Action::start);
    CHECK(l.tick({2,10,t+9100,t+11100,2000},t+11100,{web,81100}).target==77100);
}
static void testBranch(){
    // Full rewind followed by 14.672 s of new samples, then another 15.032 s.
    const Clock event=t+15400;
    const Signal done{2,9,t,event,15006};
    auto first=[&](){
        auto line=ready();
        const auto d=line.tick(done,event,{web,95400});
        CHECK(d.action==Action::seek && d.target==64994);
        return line;
    };
    auto branch=[&](Timeline& l){
        const Reading ack{web,65644};
        l.tick(done,event+650,ack);
        CHECK(l.join_confirmed(done.serial,done,event+650,ack));
        CHECK(!l.join_confirmed(done.serial,done,event+650,ack));
    };
    auto line=first();
    branch(line);
    for(int i=730;i<=15322;i+=80)
        line.tick(done,event+i,{web,64994+i});
    Clock press=event+15322;
    CHECK(line.tick({1,10,press,press},press,{web,80316}).action==Action::start);
    auto result=line.tick({2,10,press,press+15500,15032},press+15500,{web,95816});
    CHECK(result.action==Action::seek && result.target==65284);
    line=first();branch(line);
    press=event+744;
    line.tick({1,10,press,press},press,{web,65738});
    result=line.tick({2,10,press,press+1000,981},press+1000,{web,66738});
    CHECK(result.action==Action::seek && result.target==64757);
    // Missing acknowledgements, a context reset, an unrelated session and a
    // scrub between the last poll and the new press must never restore history.
    for(int mode=0;mode<6;mode++){
        auto tl=first();
        auto k=web;
        if(mode==1)++k.session;
        if(mode==2)tl.reset_playback();
        const Clock elapsed=mode==3?1500:650;
        const Reading ack{k,64994+int(elapsed)+(mode==4?8000:0)};
        tl.tick(done,event+elapsed,ack);
        if(mode!=0){
            auto packet=done;if(mode==5)++packet.serial;
            CHECK(!tl.join_confirmed(done.serial,packet,event+elapsed,ack));
        }
        CHECK(!tl.available());
    }
    line=first();branch(line);
    line.tick({1,10,press,press},press,{web,90000});
    CHECK(line.tick({2,10,press,press+1000,980},press+1000,{web,91000}).action==Action::skip);
}
static void testQuickRepeat(){
    const Clock end=t+3000;
    const Signal done{2,9,t,end,3000};
    auto first=[&](){
        auto l=ready();
        const auto d=l.tick(done,end,{web,83000});
        CHECK(d.action==Action::seek && d.target==77000);
        return l;
    };
    // Vary packet order, including a start and receipt in one frame.
    for(unsigned delay:{156u,250u,300u,649u,650u,651u,850u,1000u}){
        for(unsigned lag:{0u,15u}){
            auto l=first();
            const Clock press=end+delay;
            const Signal next{1,10,press,press};
            const Reading r{web,77000+int(delay+lag)};
            if(delay>650)l.tick(done,end+650,{web,83650});
            if(delay+lag>1000)continue;
            CHECK(l.pending_receipt(9));
            CHECK(l.join_confirmed(9,next,press+lag,r));
            CHECK(!l.pending_receipt(9));
            CHECK(l.tick(next,press+lag,r).action==Action::start);
            const Signal finish{2,10,press,press+1000,1000};
            const Reading last{web,78000+int(delay)};
            auto d=l.tick(finish,press+1000,last);
            CHECK(d.action==Action::seek && d.target==76000+int(delay));
            for(unsigned i=1;i<1000;++i)
                CHECK(l.tick(finish,press+1000+i,last).action==Action::quiet);
        }
    }
    // An ordinary early poll and a delayed acknowledgement after two polls.
    for(unsigned age:{156u,329u,650u,930u}){
        auto l=first();
        for(unsigned ms=650;ms<age;ms+=80)l.tick(done,end+ms,{web,83000+int(ms)});
        const Reading ack{web,77000+int(age)};
        CHECK(l.join_confirmed(9,done,end+age,ack));
        CHECK(l.tick(done,end+age,ack).action==Action::quiet);
        CHECK(l.available()>=14700); // 224 samples at 80 ms less 3 s and two reserved entries.
    }
    for(int mode=0;mode<8;++mode){
        auto l=first();auto k=web;
        if(mode==1)++k.session;
        if(mode==2)++k.song;
        if(mode==3)l.reset_playback();
        if(mode==4)l.tick(done,end+650,{});
        if(mode==5)k.route=Route::spotify;
        const Clock age=mode==4?800:300;
        Signal stamp{1,10,end+age,end+age};
        if(mode==6)stamp.started=end-1;
        CHECK(!l.join_confirmed(mode==0?8:9,stamp,end+age,{k,int(77000+age+(mode==7?4000:0))}));
        CHECK(l.available()==0);
    }
}
int main(){
    testQuickRepeat();
    testBranch();
    testRoutes();
    vice_air::Publisher producer;
    Reader reader;
    Signal s;
    CHECK(!reader.read(GetTickCount64(),s));
    reader.close(); CHECK(producer.open()); CHECK(reader.read(GetTickCount64(),s));CHECK(s.phase==0);
    producer.start(); CHECK(reader.read(GetTickCount64(),s));CHECK(s.phase==1);
    const Clock start=s.started;
    const unsigned serial=s.serial;
    Timeline l;
    for(int i=2200;i>=100;i-=100)l.tick({0,5},start-i,{web,70000-i});
    CHECK(l.tick(s,start,{web,70000}).action==Action::start);
    Sleep(180);producer.finish(.155);
    CHECK(reader.read(GetTickCount64(),s));CHECK(s.phase==2 && s.serial==serial && s.back==155);
    auto out=l.tick(s,s.event,{web,70180});CHECK(out.action==Action::seek && out.target==69845);
    CHECK(l.tick(s,s.event+16,{web,70196}).action==Action::quiet);
    producer.start();CHECK(reader.read(GetTickCount64(),s));CHECK(s.serial!=serial);
    producer.cancel();CHECK(reader.read(GetTickCount64(),s));CHECK(s.phase==0);
    producer.close();reader.close();
    std::puts("PASS: real cross-plugin protocol, same-track time alignment, duplicate, cancellation, stale, interruption and route checks");
}