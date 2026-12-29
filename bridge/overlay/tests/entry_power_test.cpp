#include "entry_power.hpp"
#include <cassert>
#include <cstdio>
using E=viceair::EntryPower;
using Event=E::Event;
using Check=E::Check;
struct Car {
    E power;
    E::Sample s{};
    int calls=0,checks=0;
    Check state=Check::ready;
    std::optional<bool> reply=true;
    Event tick(uint64_t t){
        s.now=t;
        return power.tick(s,[&]{++checks;return state;},[&]{++calls;return reply;});
    }
    void foot(uint64_t t){
        s={};s.onFoot=true;tick(t);tick(t+300);
    }
    Event enter(uint64_t t,bool enabled=true,bool alreadyOn=false){
        s={};s.inVehicle=true;s.entering=true;s.automatic=enabled;s.powered=alreadyOn;s.custom=true;
        auto e=tick(t);s.entering=false;return e;
    }
    Event advance(uint64_t t,int count=10){
        Event last{};
        for(int i=0;i<count;++i){auto e=tick(t+100*i);if(e!=Event::none)last=e;}
        return last;
    }
    void ready(){foot(100);assert(enter(500)==Event::armed);}
};
int main(){
    {Car v;v.ready();
     assert(v.advance(500,5)==Event::none && !v.calls);
     assert(v.tick(1000)==Event::requested && v.calls==1);
     v.s.powered=true;assert(v.tick(1100)==Event::confirmed);
     v.s.powered=false;v.advance(1200,120);assert(v.calls==1); // manual off stays off
     v.foot(14000);v.enter(14500);assert(v.advance(14500)==Event::requested && v.calls==2);}
    {Car v;v.ready();v.state=Check::parked;assert(v.advance(500,110)==Event::engineOff && v.calls==0 && v.checks<45);
     v.state=Check::ready;assert(v.advance(11600)==Event::requested);assert(v.tick(14300)==Event::unconfirmed);
     v.advance(14400);assert(v.calls==1);}
    for(auto c:{Check::passenger,Check::other,Check::alreadyOn}){Car v;v.ready();v.state=c;v.advance(500);v.state=Check::ready;v.advance(1500);assert(!v.calls);}
    {Car v;assert(v.enter(500)==Event::none);v.advance(500);assert(!v.calls&&!v.checks);} // loaded in car
    {Car v;v.foot(1);v.enter(500,false);v.advance(500);assert(!v.calls&&!v.checks);}
    {Car v;v.foot(1);v.enter(500,true,true);v.s.powered=false;v.advance(500);assert(!v.calls&&!v.checks);}
    {Car v;v.ready();v.s.block=true;v.advance(500,25);assert(!v.calls&&!v.checks);v.s.block=false;assert(v.advance(3000)==Event::requested);}
    {Car v;v.ready();v.s.custom=false;v.advance(500);assert(!v.calls);v.s.custom=true;assert(v.advance(1550)==Event::requested);}
    {Car v;v.ready();v.advance(500,4);v.s.powered=true;v.tick(900);v.s.powered=false;v.advance(1000);assert(!v.calls);}
    {Car v;v.ready();v.advance(500,4);v.s.manual=true;v.tick(900);v.s.manual=false;v.advance(1000);assert(!v.calls);}
    {Car v;v.ready();v.s.otherStation=true;v.s.custom=false;v.advance(500);v.s.otherStation=false;v.s.custom=true;v.advance(1600);assert(!v.calls);}
    {Car v;v.ready();v.advance(500,3);v.state=Check::wait;v.advance(800,5);v.state=Check::ready;v.advance(1300,3);assert(!v.calls);assert(v.advance(1600)==Event::requested);}
    {Car v;v.ready();v.advance(500,4);v.tick(9900);assert(!v.calls);assert(v.advance(10000)==Event::requested);}
    {Car v;v.ready();v.s.block=true;v.advance(500);v.s.block=false;v.advance(31500);assert(!v.calls);}
    {Car v;v.ready();v.state=Check::parked;v.advance(500,2950);
     assert(v.calls==0 && v.checks<600);v.state=Check::ready;
     assert(v.advance(295500,12)==Event::requested && v.calls==1);}
    {Car v;v.ready();v.state=Check::parked;v.advance(500,450);
     v.s.manual=true;v.tick(45500);v.s.manual=false;v.state=Check::ready;
     v.advance(45600);assert(!v.calls);}
    {Car v;v.ready();v.state=Check::wait;v.advance(500,330);v.state=Check::ready;
     v.advance(33500);assert(!v.calls);}
    {Car v;v.ready();v.advance(500,3);v.enter(800);v.advance(1000);assert(!v.calls);} // new vehicle, no walking
    {Car v;v.ready();v.advance(500,4);v.power.reset();v.advance(1000);assert(!v.calls);}
    {Car v;v.ready();v.reply=false;assert(v.advance(500)==Event::refused);v.advance(1500);assert(v.calls==1);}
    {Car v;v.ready();v.reply=std::nullopt;assert(v.advance(500)==Event::fault && v.power.disabled);
     v.power.reset();v.foot(2200);v.enter(2600);v.advance(2600);assert(v.calls==1);}
    // At 7, 15, 30, 60 and 144 fps an already stable car should engage once
    // within one second, with no inspections at all once it is powered.
    for(int hz:{7,15,30,60,144}){
        Car v;v.ready();int start=0;
        for(int i=0;i<hz*20;++i){
            int t=500+i*1000/hz;
            if(v.tick(t)==Event::requested){start=t;v.s.powered=true;}
        }
        assert(start>=980 && start<=1500 && v.calls==1 && v.checks<=5);
    }
    std::puts("PASS stable ignition at 7-144 fps, delays, manual off, real re-entry, loading, passenger, wrong station, timing, fail closed");
}
