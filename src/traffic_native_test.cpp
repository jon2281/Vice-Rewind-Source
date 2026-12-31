// Synthetic ViceHook native table. Exercise the production adapter, including
// packing, ownership and late result cleanup, without a game or a VISE host.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include "natives.h"
#include "traffic_request.h"
namespace {
struct { bool seen=false;bool last(Entity) const {return seen;} } g_timeline;
bool g_rewinding=true;
unsigned g_ghostRound=1;
double g_cursor=13;
Entity g_player{7,99};
constexpr Entity car{0xA43223452345ABCDull,0xCAB1000012345678ull};
constexpr uint64_t testModel=0x9bcd024254346789ull;
struct Driver {
    bool playerInside=false,occupied=false,present=true,other=false;
    unsigned frames=0,created=0,removed=0,disowned=0,released=0,dropped=0;
    int result=2;
    unsigned endAt=0;
} d;
bool seated(Ped p,Vehicle e){assert(p==g_player && e==car);return d.playerInside;}
void remove(Entity e){assert(e==car);++d.removed;}
uint64_t entityModelKey(Entity e){assert(e==car);return d.other?testModel+1:testModel;}
#include "traffic_request.inc"
uint64_t hashId, args[16],returns[16];
unsigned cellsUsed;
}
VH_API BOOL nativeExists(uint64_t){return d.present;}
VH_API void nativeInit(uint64_t id){hashId=id;cellsUsed=0;}
VH_API void nativePush64(uint64_t cell){assert(cellsUsed<16);args[cellsUsed++]=cell;}
VH_API void scriptWait(DWORD ms){assert(!ms);if(++d.frames==d.endAt)++g_ghostRound;assert(d.frames<12);}
VH_API BOOL spawnVehicle(uint64_t key,Vector3,float,Vehicle* out){
    assert(!d.present && key==testModel);*out=car;return TRUE;
}
VH_API uint64_t* nativeCall(){
    std::fill(std::begin(returns),std::end(returns),uint64_t{});
    switch(hashId){
        case 0x622A2E49ED7C4747ull:assert(cellsUsed==1 && args[0]==testModel);returns[0]=d.frames?1:0;break;
        case 0x9DB903CF05D701C5ull:assert(cellsUsed==1 && args[0]==testModel);break;
        case 0xD742B065B5269106ull:assert(cellsUsed==1 && args[0]==testModel);++d.dropped;break;
        case 0x5649534554525631ull: {
            assert(cellsUsed==4 && args[0]==testModel);
            Vector3 xyz;float heading;
            std::memcpy(&xyz,args+1,sizeof(xyz));std::memcpy(&heading,args+3,sizeof(heading));
            assert(xyz.x==14 && xyz.y==-29 && xyz.z==-38 && heading==1.25f);
            ++d.created;returns[0]=493;break;
        }
        case 0x5649534554525231ull:
            assert(cellsUsed==1 && args[0]==493 && !d.released);
            returns[0]=d.frames<4?1:d.result;returns[1]=car.a;returns[2]=car.b;break;
        case 0x5649534554525831ull:assert(cellsUsed==1 && args[0]==493);++d.released;break;
        case 0xD1F0E9882BD42914ull:
            assert(cellsUsed==2 && (args[0]==car.a || args[0]==g_player.a));returns[0]=1;break;
        case 0xA03313B33C26950Bull:
            assert(cellsUsed==2 && args[0]==car.a && args[1]==car.b);returns[0]=1;break;
        case 0x8F49AC9944BF22DDull:
            assert(cellsUsed==3 && args[0]==car.a && args[1]==car.b && int(args[2])==-1);
            if(d.occupied)returns[0]=9;break;
        case 0xBE729DC69D64058Bull:assert(cellsUsed==1);++d.disowned;break;
        default:assert(false);
    }
    return returns;
}
int main(int argc,char**){
    using namespace traffic_request;
    auto job=[](){return CarRequest{testModel,Vector3{14,-29,-38},1.25f,g_ghostRound,2};};
    if(argc>1){
        d.present=false;
        auto x=job();assert(run(x,g_carModels)==End::legacy && x.made==car && !d.created && !d.released);
        return 0;
    }
    for(int i=0;i<9;++i){
        d={};g_timeline.seen=i==5;
        if(i==1)d.endAt=3;
        if(i==2)d.endAt=1;
        if(i==3)d.playerInside=true;
        if(i==4)d.occupied=true;
        if(i==6)d.result=3;
        if(i==7)d.result=0;
        if(i==8)d.other=true;
        auto x=job();auto end=run(x,g_carModels);
        assert(end==(i==0?End::ready:i<=2?End::expired:i==6?End::failed:i==7?End::unknown:End::invalid));
        assert(d.removed==unsigned(i==1) && d.disowned==unsigned(i==8));
        assert(d.released==unsigned(i!=2) && d.released==d.created && d.dropped==1);
        assert((i==0 && x.made==car) || (i!=0 && !x.made.valid()));
        for(auto id:g_carRequests)assert(!id);
        for(auto m:g_carModels.owners)assert(!m.users);
    }
    d={};auto pending=job();
    assert(g_carModels.acquire(pending));
    assert(pending.create()==493);
    CarRequest::shutdown();CarRequest::shutdown();
    assert(d.released==1 && d.dropped==1 && !d.removed);
    std::puts("PASS tracked ABI, fallback, exact handle, occupied car, expiry, cleanup, player and unload");
}
