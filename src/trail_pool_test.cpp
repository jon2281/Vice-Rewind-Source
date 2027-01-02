// Test the production script loop with simulated game calls, no game or controller.
#define VICE_TRAIL_TEST
#include "vehicle_trail.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <set>
#include <vector>
static unsigned checks;
#define CHECK(expr) do {++checks;if(!(expr)){std::fprintf(stderr,"Check failed at %d: %s\n",__LINE__,#expr);std::exit(1);}}while(false)
using Any=std::uintptr_t;
using Key=vice_trail::Key;
constexpr bool TRUE=true,FALSE=false;
struct Entity{
 Key id=0;
 bool valid()const{return id!=0;}
 bool operator==(Entity other)const{return id==other.id;}
 bool operator!=(Entity other)const{return !(*this==other);}
};
using Vehicle=Entity;
using Ped=Entity;
struct Vector3{float x=0,y=0,z=0;};
struct Size{bool ok=false;};
enum class Kind{Sandevistan,None};
struct Copy{Entity ped{};double age=-1;};
constexpr int kMostCars=6;
Copy g_cars[kMostCars]{};
Size g_carSize;
bool g_carPlaced=false,g_running=false,protectedScene=false;
struct Settings{Kind kind=Kind::Sandevistan;int copies=8;}g_set;
Entity g_carOf,source,driver{101};
constexpr auto fixtureKey=0x900A0000FACADE11ull;
Key modelKey=fixtureKey,wanted=0;
bool occupied=false,ambiguous=false,rails=false;
unsigned spawns=0,deleted=0,mutations=0,serial=0;
int race=0;
std::set<Key> copies;
std::vector<Key> order;
void logLine(const char*){}
Size sizeOf(Entity e){CHECK(e==source);return {true};}
namespace vice_trail{
Key model(Entity e){return race==5 && e.id>=5000 ? modelKey+1:modelKey;}
Type vehicleType(Key m){
 return identify(m,[](Key id){return race!=7||id!=Heli;},[](Key id,Key k){
  CHECK(k==modelKey);return id==wanted || (ambiguous && id==Car);
 });
}
}
namespace vice_scene{bool blocked(){return protectedScene;}}
namespace PLAYER {Ped PLAYER_PED_ID(){return driver;}}
namespace PED{
bool IS_PED_IN_ANY_VEHICLE(Ped,bool,bool,bool){return source.valid();}
Entity GET_VEHICLE_PED_IS_USING(Ped,bool){return source;}
}
namespace VEHICLE{
Entity GET_PED_IN_VEHICLE_SEAT(Entity,int){return occupied?driver:Entity{};}
int GET_VEHICLE_NUMBER_OF_PASSENGERS(Entity){return race==9;}
}
void change(Entity e){CHECK(e!=source&&e!=driver&&copies.count(e.id)&&!occupied);++mutations;}
namespace ENTITY{
bool DOES_ENTITY_EXIST(Entity e){return e.valid()&&(e==driver||e==source||copies.count(e.id));}
bool IS_ENTITY_A_VEHICLE(Entity e){return e!=driver;}
Vector3 GET_ENTITY_COORDS(Entity e,bool){CHECK(e==source);return {1,2,3};}
void DELETE_ENTITY(Any handle){const auto e=*reinterpret_cast<Entity*>(handle);CHECK(e!=source && copies.erase(e.id)==1);++deleted;}
void SET_ENTITY_COLLISION(Entity e,bool,bool,bool){change(e);}
void FREEZE_ENTITY_POSITION(Entity e,bool){change(e);}
void SET_ENTITY_INVINCIBLE(Entity e,bool){change(e);}
}
namespace world{
bool railSpeed(Entity){return rails;}
int partsOf(Entity){return 1;}
void dress(Entity e,int){change(e);}
}
void removeCopy(Copy& c){if(c.ped.valid()&&ENTITY::DOES_ENTITY_EXIST(c.ped))ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&c.ped));c={};}
bool spawnVehicle(Key m,Vector3 at,float,Vehicle* out){
 CHECK(m==modelKey && at.z==-37);
 ++spawns; order.push_back(m);
 if(race==1)return false;
 if(race==2){*out=source;return true;}
 out->id=5000+spawns; copies.insert(out->id);
 if(race==3)source={};
 if(race==4)occupied=true;
 if(race==6)g_running=true;
 if(race==8)protectedScene=true;
 return true;
}
#include "trail_pool.inc"
double t=0;
void simulate(int samples){while(samples--){keepCars(driver,t);t+=.25;}}
void next(Key type,int during=0){
 for(auto& c:g_cars)c={};
 copies.clear();source={1000+(++serial)};wanted=type;race=during;
 g_running=protectedScene=occupied=ambiguous=rails=false;
 mutations=deleted=spawns=0;modelKey=fixtureKey;order.clear();
}
int main(){
 using namespace vice_trail;
 for(auto bad:{Plane,Heli,Boat,JetSki,Train,Key(0)}){
  next(bad);simulate(4*60*60);CHECK(spawns==0 && mutations==0);
  if(bad){next(bad);ambiguous=true;simulate(240);CHECK(spawns==0);}
 }
 for(auto good:{Car,Bike,Cycle,Quad}){
  next(good);simulate(8);CHECK(spawns==0);simulate(240);CHECK(spawns==6 && mutations==24 && copies.size()==6);
  auto first=order;
  copies.clear();simulate(4*600);CHECK(spawns==6 && g_visit.interrupted);
  next(good);simulate(250);CHECK(first==order);
 }
 for(int code:{1,2,3,4,5,6,7,8,9}){
  next(Car,code);simulate(240);
  CHECK(spawns==(code==7?0u:1u));CHECK(mutations==0);
  CHECK(deleted==((code==3 || code==6 || code==8)?1u:0u));
 }
 next(Car);modelKey=0;simulate(300);CHECK(!spawns);
 next(Car);rails=true;simulate(300);CHECK(!spawns);
 next(Car);g_set.copies=0;simulate(300);CHECK(!spawns);
 next(Car);g_set.copies=2;simulate(300);CHECK(spawns==2);
 wanted=Heli;modelKey=fixtureKey+19;simulate(480);CHECK(spawns==2 && copies.empty());
 next(Plane);simulate(9);next(Boat);simulate(9);next(Heli);simulate(9);CHECK(spawns==0);
 std::printf("Trail pool PASS %u checks, zero spawns for simulated flights and watercraft, transient loss and late returns covered\n",checks);
}
