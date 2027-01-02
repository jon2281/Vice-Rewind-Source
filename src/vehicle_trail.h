// Vice Rewind. GPL-3.0. Vehicle visuals must never create traffic during normal play.
#pragma once
#include <array>
#include <cstdint>
#include <cmath>
#include <utility>
namespace vice_trail {
using Key=std::uint64_t;
// VISE Native SDK. Pass the whole model key, including its upper 32 bits.
constexpr Key Plane=0x535078529427C5E3ull, Heli=0x6241EB3F464A92E9ull;
constexpr Key Boat=0xA48BC4EA86630383ull, JetSki=0xB9874E62FB539C94ull, Train=0x3E120E8B03F73707ull;
constexpr Key Car=0x53852E42645E00E9ull, Bike=0xDEDA33888CCE42E0ull;
constexpr Key Cycle=0xD7CA5AE9D45F5198ull, Quad=0xEAFCEB0E8164EABFull;
enum class Type : unsigned { unknown, car, bike, plane, helicopter, boat, watercraft, rail };
constexpr bool road(Type t){return t==Type::car || t==Type::bike;}
template<class Available,class Check>
Type identify(Key model,Available available,Check check){
 if(!model)return Type::unknown;
 // Ambiguous and incomplete classifications fail closed. A seaplane or an
 // amphibious car must never get a physical trail, even if CAR also says yes.
 for(const auto& p:std::array<std::pair<Key,Type>,5>{{
   {Plane,Type::plane},{Heli,Type::helicopter},{Boat,Type::boat},
   {JetSki,Type::watercraft},{Train,Type::rail}}}){
  if(!available(p.first))return Type::unknown;
  if(check(p.first,model))return p.second;
 }
 if(available(Car) && check(Car,model))return Type::car;
 for(auto key:{Bike,Cycle,Quad})if(available(key) && check(key,model))return Type::bike;
 return Type::unknown;
}
// One ticket per slot, acquired before a yielding call. A disappearing or
// rejected copy cannot trigger a stream of replacement requests.
struct Visit {
 Key model=0;
 Type type=Type::unknown;
 unsigned attempted=0;
 bool interrupted=false;
 bool claim(unsigned i,unsigned total){
  if(!model || !road(type) || interrupted || i>=total || i>=6 || (attempted&(1u<<i)))return false;
  attempted|=1u<<i;
  return true;
 }
 bool valid(bool sameVisit,bool currentlyRewinding,bool blocked)const{
  return road(type) && !interrupted && sameVisit && !currentlyRewinding && !blocked;
 }
 void stop(){interrupted=true;}
};
#ifndef VICE_TRAIL_TEST
inline Type vehicleType(Key key){
 // Runs only from the script fiber. Cache immutable type by full model ID.
 struct Slot {Key key=0; Type value=Type::unknown;};
 static std::array<Slot,128> cache{};
 if(!key)return Type::unknown;
 auto& slot=cache[(key^(key>>32))%cache.size()];
 if(slot.key!=key){
  slot={key,identify(key,[](Key n){return nativeExists(n)!=FALSE;},
      [](Key n,Key k){return vh::invoke<BOOL>(n,k)!=FALSE;})};
 }
 return slot.value;
}
inline Key model(Entity e){return vh::invoke<Key>(0x6DEF2C9A2589560Cull,e);}
#endif
}
