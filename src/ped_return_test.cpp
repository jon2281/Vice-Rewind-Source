#include "ped_return.h"
#include <cassert>
struct Target {
    bool isVehicle=false,isObject=false,isProjectile=false,dead=false,down=false,flying=false,freeFall=false;
    int parachute=-1;
    struct Seat { bool seated=false;bool valid() const {return seated;} } vehicle;
};
int main(){
    Target s;
    ped_return::Guard g;
    assert(!g.ownPose(false,false,s) && g.ownPose(false,true,s));
    g.observe(true,false);g.observe(false,false);
    assert(g.ownPose(false,false,s) && !g.ownPose(true,true,s));
    bool* blockers[]={&s.isVehicle,&s.isObject,&s.isProjectile,&s.dead,&s.down,&s.flying,&s.freeFall,&s.vehicle.seated};
    for(auto* b:blockers){
        *b=true;assert(!g.ownPose(false,true,s));*b=false;
    }
    for(int i=0;i<4;++i){s.parachute=i;assert(!g.ownPose(false,true,s));}
    s.parachute=-1;g={};assert(!g.ownPose(false,false,s));
    g.observe(false,true);assert(g.ownPose(false,false,s));
}
