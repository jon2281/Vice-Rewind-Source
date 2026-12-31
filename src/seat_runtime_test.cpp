#ifdef NDEBUG
#undef NDEBUG
#endif
#include "seat_recovery.h"
#include "types.h"
#include <cassert>
#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <cmath>
#include <limits>

namespace {
using namespace seat_guard;
constexpr Entity testCar{20,2}, player{10,1}, driver{30,3}, passenger{40,4}, truck{21,2};
constexpr float kCloseRadius=45;
constexpr Ped g_player = player;
struct Doing { int slot=5; };
struct State {
    double t=0;
    Vehicle vehicle=testCar;
    int seat=-1;
    bool dead=false, down=false, bird=false, flying=false, jacked=false, freeFall=false;
    int parachute=-1;
    Doing doing{};
    Vector3 pos{};
};
using Track = std::deque<State>;
struct Live { bool revived=false, gameFrozen=false; };
struct Active { Ped e=driver; Live live{}; const Track* track=nullptr; };
struct Less { bool operator()(Entity sampleActor, Entity b) const {return sampleActor.a<b.a || (sampleActor.a==b.a && sampleActor.b<b.b);} };
struct Look { uint64_t model=42; };
struct {
    bool present=true, valid=true, dead=false, onFire=false, frozen=false, scripted=false;
    bool speech=false, protectedBlock=true, blocked=false, entering=false, combat=false;
    bool jacked=false, hurt=false, ragdoll=false, human=true, playerNpc=false, synthetic=false;
    bool supported=true, onMission=false, scene=false, carType=true, free=true;
    bool sitting=false, inAny=false, falling=false, engineAccepts=true;
    Entity occupant{}, usingCar{}, playerCar{};
    uint64_t clock=1000, model=42;
    Vector3 carPos{1,0,0}, npcPos{2,0,0};
    int writes=0, calls=0;
    std::string log;
} sim;
struct Guard { bool reported()const{return sim.scene;} } g_sceneGuard;
struct Falls { bool last(Entity)const{return sim.falling;} } g_falls;
std::set<Entity,Less> g_deaf;
std::map<Entity,Look,Less> g_looks;
double g_clock=1.,g_deafUntil=1.4;
uint64_t GetTickCount64(){return sim.clock;}
bool nativeExists(uint64_t){return sim.supported;}
bool isKept(Entity){return sim.synthetic;}
bool talkingOrListening(Entity){return sim.speech;}
uint64_t entityModelKey(Entity id){return id==driver ? 99 : sim.model;}
bool seated(Ped p,Vehicle v){return p==driver && v==testCar && sim.sitting;}
float distSq(Vector3 sampleActor,Vector3 b){float x=sampleActor.x-b.x,y=sampleActor.y-b.y,z=sampleActor.z-b.z;return x*x+y*y+z*z;}
void logLine(const char* line){sim.log=line;}
namespace vice_recovery {bool freeRoam(){return !sim.onMission;}}
namespace ENTITY {
bool DOES_ENTITY_EXIST(Entity){++sim.calls;return sim.present;}
bool IS_ENTITY_A_VEHICLE(Entity e){return sim.valid && e==testCar;}
bool IS_ENTITY_A_PED(Entity p){return sim.valid && p==driver;}
bool IS_ENTITY_DEAD(Entity){return sim.dead;}
bool IS_ENTITY_A_MISSION_ENTITY(Entity){return sim.scripted;}
bool _IS_ENTITY_FROZEN(Entity){return sim.frozen;}
Vector3 GET_ENTITY_COORDS(Entity e,bool){return e==testCar ? sim.carPos : e==driver ? sim.npcPos : Vector3{};}
}
namespace FIRE {bool IS_ENTITY_ON_FIRE(Entity){return sim.onFire;}}
namespace PED {
bool IS_PED_HUMAN(Ped){return sim.human;}
bool IS_PED_A_PLAYER(Ped){return sim.playerNpc;}
Vehicle GET_VEHICLE_PED_IS_USING(Ped p,bool){return p==player ? sim.playerCar : sim.usingCar;}
bool IS_PED_IN_ANY_VEHICLE(Ped,bool,bool,bool){return sim.inAny;}
bool IS_PED_GETTING_INTO_A_VEHICLE(Ped){return sim.entering;}
bool IS_PED_FATALLY_INJURED(Ped){return sim.hurt;}
bool IS_PED_RAGDOLL(Ped){return sim.ragdoll;}
bool IS_PED_JACKING(Ped){return sim.jacked;}
bool IS_PED_BEING_JACKED(Ped){return sim.jacked;}
bool IS_PED_IN_COMBAT(Ped,Ped){return sim.combat;}
bool _GET_BLOCKING_OF_NON_TEMPORARY_EVENTS(Ped){return sim.protectedBlock;}
void SET_PED_INTO_VEHICLE(Ped p, Vehicle v, int index){
    assert(p==driver && v==testCar && index==-1 && !sim.occupant.valid());
    assert(sim.free && !sim.entering && !sim.inAny && !sim.sitting);
    ++sim.writes;
    if(sim.engineAccepts){sim.occupant=p;sim.sitting=true;sim.usingCar=v;}
}
}
namespace VEHICLE {
Ped GET_PED_IN_VEHICLE_SEAT(Vehicle v,int seat){assert(v==testCar && recorded(seat));return sim.occupant;}
bool IS_VEHICLE_SEAT_FREE(Vehicle,int){return sim.free && !sim.occupant.valid();}
bool IS_THIS_MODEL_A_CAR(uint64_t){return sim.carType;}
}
#include "seat_runtime.inc"

Track history;
Active sampleActor;
int misses=0;
void beginCase(){
    sim={};seatReport={};seatFollow.clear();seatNativeChecks=seatChecksSupported();seatFreeRoam=true;
    history.clear();
    for(int i=0;i<=6;i++){State s;s.t=0.7+i*0.05;history.push_back(s);}
    sampleActor={driver,{},&history};misses=0;g_clock=1.;g_deafUntil=1.4;
    g_deaf={driver};g_looks={{testCar,{42}}};
}
void release(){
    countSeat(sampleActor,history.back(),1.,4,sim.playerCar,misses);
    startSeatChecks();
}
void tick(unsigned ms,bool held=false){
    sim.clock=1000+ms;g_clock=1.+ms*0.001;followSeats(held);
}
int testedBranches = 0;
void expectNoWrite(){
    ++testedBranches;
    tick(60);tick(250);tick(370);
    if (sim.writes || seatFollow.count) std::fprintf(stderr,"Unexpected write or open job in case %d. %s\n",testedBranches,sim.log.c_str());
    assert(sim.writes==0 && !seatFollow.count);
}

void transitions(){
    Attempts<Entity> retry{};
    retry.target(testCar,-1);
    for(int i=0;i<20;++i)assert(retry.take(20));
    retry.target(testCar,-1);assert(!retry.take(20));
    retry.target(testCar,0);assert(retry.take(20) && retry.tries==1);
    retry.target(truck,0);assert(retry.take(20) && retry.tries==1);
    retry.target({},0);assert(retry.take(20) && retry.tries==1);
    for(int i=0;i<2000;++i){retry.target(i%2 ? testCar : truck,-1);retry.take(20);}
    assert(retry.total==60);
    assert(canPlace(driver,Entity{},-1) && canPlace(driver,driver,7));
    assert(!canPlace(driver,passenger,-1) && !canPlace(driver,player,1));
    assert(!canPlace(driver,Entity{},8) && !canPlace(Entity{},Entity{},-1));
    beginCase();assert(stable(history,1.,testCar,-1));
    history[4].seat=1; assert(!stable(history,1.,testCar,-1));
    beginCase(); history[5].vehicle=truck;assert(!stable(history,1.,testCar,-1));
    beginCase(); history[5].doing.slot=3;assert(!stable(history,1.,testCar,-1));
    beginCase(); history[5].jacked=true;assert(!stable(history,1.,testCar,-1));
    beginCase(); history.resize(1);assert(!stable(history,1.,testCar,-1));
    beginCase();history.push_back({1.1,truck,0});assert(stable(history,1.,testCar,-1));
}
void successfulAndMissed(){
    beginCase(); release();assert(misses==1 && seatFollow.count==1);
    tick(54);assert(sim.writes==0);
    tick(55);assert(sim.writes==1 && seatReport.tried==1 && !seatReport.fixed);
    tick(150);assert(sim.writes==1 && seatFollow.count==1);
    tick(241);assert(sim.writes==1 && seatReport.fixed==1 && !seatFollow.count);
    tick(245);assert(sim.writes==1);
    beginCase();sim.engineAccepts=false;release();tick(63);tick(249);
    assert(sim.writes==1 && !seatReport.fixed && seatReport.unresolved==1);
    beginCase();release();sim.occupant=driver;sim.sitting=true;expectNoWrite();
    assert(seatReport.settled==1 && !seatReport.fixed);
    beginCase();sim.occupant=driver;sim.sitting=true;release();assert(!misses);
    tick(60);tick(245);assert(!sim.writes && seatReport.held==1);
    beginCase();sim.occupant=driver;sim.sitting=true;release();sim.occupant={};sim.sitting=false;
    expectNoWrite();assert(seatReport.left==1);
    beginCase();release();tick(166);assert(sim.writes==0 && seatReport.unresolved==1);
    beginCase();release();int before=sim.calls;tick(370);assert(!sim.writes && sim.calls==before && seatReport.expired==1);
    beginCase();release();tick(60,true);assert(!seatFollow.count);expectNoWrite();
    beginCase();release();seatFollow.clear();expectNoWrite();
}

void safety(){
    // Refuse both an existing occupant and a passenger who arrived after thaw.
    beginCase();sim.occupant=player;release();expectNoWrite();assert(seatReport.occupied==1);
    beginCase();sim.occupant=driver;sim.sitting=false;release();expectNoWrite();assert(seatReport.blocked==1);
    beginCase();sim.sitting=true;release();expectNoWrite();assert(seatReport.moved==1);
    beginCase();sim.present=false;release();expectNoWrite();assert(seatReport.missing==1);
    beginCase();sampleActor.e=player;release();expectNoWrite();assert(seatReport.players==1);
    beginCase();sampleActor.live.revived=true;release();expectNoWrite();
    beginCase();sampleActor.live.gameFrozen=true;release();expectNoWrite();
    beginCase();sim.playerCar=testCar;release();expectNoWrite();
    beginCase();sim.synthetic=true;release();expectNoWrite();
    beginCase();seatFreeRoam=false;release();expectNoWrite();
    beginCase();sim.supported=false;seatNativeChecks=seatChecksSupported();release();expectNoWrite();
    using Change = void (*)();
    const Change changes[] = {
        []{sim.occupant=passenger;}, []{sim.occupant=player;}, []{sim.playerCar=testCar;},
        []{sim.usingCar=truck;}, []{sim.usingCar=testCar;}, []{sim.inAny=true;},
        []{sim.entering=true;}, []{sim.free=false;}, []{sim.dead=true;},
        []{sim.valid=false;}, []{sim.present=false;}, []{sim.model=43;},
        []{sim.onMission=true;}, []{sim.scene=true;}, []{sim.scripted=true;},
        []{sim.falling=true;}, []{sim.frozen=true;}, []{sim.onFire=true;},
        []{sim.speech=true;}, []{sim.protectedBlock=false;}, []{g_deaf.clear();},
        []{sim.combat=true;}, []{sim.hurt=true;}, []{sim.jacked=true;},
        []{sim.ragdoll=true;}, []{sim.carType=false;}, []{sim.human=false;},
        []{sim.playerNpc=true;}, []{sim.npcPos.x=10;}, []{sim.carPos.x=sim.npcPos.x=55;},
        []{sim.npcPos.x=std::numeric_limits<float>::quiet_NaN();},
        []{g_deafUntil=1.01;}
    };
    for(auto change:changes){beginCase();release();assert(seatFollow.count==1);change();expectNoWrite();}
    // The final occupancy check must still work after a clean preflight.
    beginCase();release();sim.clock=1070;
    seatFollow.poll(sim.clock,inspectSeat,[](SeatSlot& job,Action action){
        assert(action==Action::place);
        sim.occupant=player;recordSeat(job,action);
        assert(!job.watch.attempted);
    });
    assert(!sim.writes && seatReport.blocked==1 && !seatFollow.count);expectNoWrite();
}
void denseTraffic(){
    Batch<Entity> batch;
    for(unsigned i=0;i<250;++i){
        SeatSlot s{};s.ped={1u+i,0};s.watch.confirmed=i!=249;s.metresSq=static_cast<float>(i);
        batch.offer(s);
    }
    assert(batch.count==capacity);batch.begin(2000);
    assert(!batch.jobs[0].watch.confirmed && batch.jobs[1].metresSq==0);
    unsigned total=0;
    for(unsigned ms=0;ms<=400;++ms){
        unsigned work=0;
        batch.poll(2000+ms,[&](const auto&){++work;return seat_guard::State::exact;},[](const auto&,Action){});
        assert(work<=perFrame);total+=work;
    }
    assert(!batch.count && total==capacity*2);
    // Expired batches issue no game calls, even if the game stalled.
    batch.offer({});batch.begin(5000);
    batch.poll(5360,[](const auto&){assert(false);return seat_guard::State::invalid;},
        [](const auto&,Action event){assert(event==Action::expired);});
    assert(!batch.count);
}
}
int main(){
    transitions();successfulAndMissed();safety();denseTraffic();
    std::puts("Seat recovery: target changes, exact-seat checks, single write, races, guards, expiry and dense traffic passed");
}
