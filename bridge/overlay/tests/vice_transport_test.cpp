#include "web_launch.hpp"
#include <cassert>
#include <iostream>
#include <limits>
#include <thread>
using namespace fm;
using namespace fm::vice_transport;
int main(){
    ExplicitPlay once{8,32,104,15,2000};
    assert(once.consume(2100,8,32,104,15,true));
    assert(!once.consume(2110,8,32,104,15,true));
    for(int i=0;i<7;++i){
        ExplicitPlay p{8,32,104,15,2000};
        assert(!p.consume(i==0?3100:i==1?1990:2200,i==2?9:8,i==3?33:32,i==4?0:104,i==5?11:15,i!=6));
        assert(!p.consume(2201,8,32,104,15,true));
    }
    ExplicitPlay desk{3,36,0,0,800};
    assert(desk.consume(910,3,36,0,0,true));
    // A leased mixer and a paused session must still show Play.
    assert(pauseButton(true,true,false,true,true));
    for(int i=0;i<5;++i)
        assert(!pauseButton(i!=0,i!=1,i==2,i!=3,i!=4));
    assert(heldSkip(true,true,true,true,false));
    for(int i=0;i<5;++i)
        assert(!heldSkip(i!=0,i!=1,i!=2,i!=3,i==4));
    // Reproduce first switch, pause, queued track, paused latch and then
    // Next received on the wheel. No accidental resume on a stale sample.
    PauseReceipt latch;
    assert(!latch.tick(true,true,1000,990,true,true));
    assert(!latch.tick(true,true,1100,1080,true,true));
    assert(!latch.tick(true,true,1260,1210,false,true));
    assert(!latch.tick(true,true,1460,1210,true,true));
    assert(!latch.tick(true,true,1500,1490,true,false));
    assert(!latch.tick(true,true,3100,1490,true,true));
    assert(latch.tick(true,true,3140,3120,true,true));
    assert(!latch.tick(true,true,3190,3120,true,true));
    assert(!latch.tick(true,true,3440,3390,false,true));
    assert(!latch.tick(true,false,3480,3400,false,true));
    assert(!latch.tick(true,true,4000,3900,true,true));
    assert(!latch.tick(false,true,4200,4170,true,true));
    Activation a{1000};
    assert(a.poll(Player::absent,1000)==Step::wait);
    assert(a.poll(Player::pending,1740)==Step::wait);
    assert(a.poll(Player::absent,1549)==Step::wait);
    assert(a.poll(Player::absent,1550)==Step::control);
    assert(a.poll(Player::paused,1050)==Step::play);
    assert(a.poll(Player::playing,1060)==Step::confirm);
    assert(a.poll(Player::ambiguous,1060)==Step::ambiguous);
    a.issued=true;
    for(int i=1100;i<7500;i+=10){
        assert(a.poll(Player::paused,i)==Step::wait);
        assert(a.poll(Player::absent,i)==Step::wait);
    }
    assert(a.poll(Player::playing,7400)==Step::confirm);
    assert(a.poll(Player::playing,7500)==Step::timeout);
    assert(a.poll(Player::paused,900)==Step::timeout);
    assert(playerWindow(L"YouTube Music") && playerWindow(L"Track - YouTube Music"));
    for(const auto w:{L"Other",L"YouTube Music - Google Chrome",L"MyYouTube Music",L"Playlist"})
        assert(!playerWindow(w));
    assert(playLabel(L"Play") && playLabel(L"Play (k)"));
    assert(!playLabel(L"Play all") && !playLabel(L"Play playlist") && !playLabel(L"Pause"));
    for(const auto w:{L"0:00 / 3:24",L"0:03/5:55",L"2:03:00 / 2:03:01",L"0:00\u00a0/\u00a00:52"})
        assert(durationLabel(w));
    for(const auto w:{L"0:00 / 0:00",L"1:00 / --",L"3:55 / 2:00",L"0:75 / 1:40",
                      L"x:22 / 5:12",L"Play",L"1:07 / 1:11 / 2:22",L"0:0 / 3:02"})
        assert(!durationLabel(w));
    using namespace radio_web;
    LaunchBox box;
    assert(!box.begin({},10));
    assert(!box.begin({17,0},10));
    auto q=box.begin({17,20},1000);
    assert(q && box.active() && !box.begin({17,20},1040));
    assert(!box.answer(q+1,Outcome::ready,1200));
    assert(box.poll(q,1850)==Outcome::starting);
    assert(box.waiting(q,2200));
    assert(box.answer(q,Outcome::ready,2300));
    assert(!box.active() && box.poll(q,2310)==Outcome::ready);
    box.end(q,true);
    assert(!box.waiting(q,2340));
    auto x=box.begin({17,20},3100);
    assert(x && x!=q);
    assert(!box.answer(q,Outcome::ready,3200));
    assert(box.poll(x,4301)==Outcome::timeout);
    box.end(x);
    auto y=box.begin({17,20},4400);
    box.end(y);
    assert(!box.answer(y,Outcome::ready,4500));
    auto z=box.begin({18,22},4800);
    for(int t=5000;t<11300;t+=400)assert(box.poll(z,t)==Outcome::starting);
    assert(box.poll(z,11301)==Outcome::timeout);
    box.end(z);
    // Timed-out replies cannot commit a subsequent session.
    for(int i=0;i<60;++i){
        auto ticket=box.begin({21,23},12000);
        std::thread worker([&]{box.answer(ticket,Outcome::ready,12100);});
        box.end(ticket,false);
        const auto again=box.begin({21,23},12200);
        worker.join();
        assert(again && box.poll(again,12300)==Outcome::starting);
        box.end(again);
    }
    Seek seek;
    using R=Seek::Receipt;
    assert(seek.plan(8,100,15,100,0,100,-5000)==10);
    assert(seek.plan(8,100,15,100,0,100,5000)==20);
    assert(seek.plan(8,100,2,100,0,100,-5000)==0);
    assert(seek.plan(8,100,98,100,0,100,5000)<100);
    assert(seek.plan(8,100,50,100,12,72,-86400000)==12);
    assert(seek.plan(8,100,68,100,0,72,5000)==72);
    assert(seek.plan(8,100,68,0,0,0,5000)<0);
    assert(seek.plan(8,100,std::numeric_limits<double>::quiet_NaN(),30,0,0,5000)<0);
    seek.accepted(8,200,20,100);
    assert(seek.plan(8,450,15,100,0,100,5000)==25.25);
    assert(seek.plan(9,450,15,100,0,100,5000)==20);
    assert(seek.plan(8,1201,12,100,0,100,5000)==17);
    assert(seek.poll(8,410,false,true,20.20,100)==R::wait);
    assert(seek.poll(8,430,true,true,15.23,100)==R::wait);
    assert(seek.poll(8,620,true,true,20.40,100)==R::confirmed);
    assert(!seek.awaiting);
    seek.accepted(8,1200,18,100);
    assert(seek.poll(9,1250,true,true,18,100)==R::changed);
    seek.accepted(9,1500,49,180);
    assert(seek.poll(9,3800,true,true,51.3,180)==R::expired);
    std::cout<<"PASS pause receipt, both switches, player identity, retries, cancellation, burst seeks, timing\n";
}
