// Private, session-only local reports. No story inference, coordinates or user IDs.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace fm::dj {
enum class Area { other, city, coast, port, hills, beach };
enum class Sky { unknown, rain, thunder, fog, sun, wind, hail, snow };
inline Area area_for(std::string_view label) {
    if (label=="Vice City") return Area::city;
    if (label=="South Coast") return Area::coast;
    if (label=="Port Gellhorn") return Area::port;
    if (label=="Leonida Highlands") return Area::hills;
    if (label=="Vice Beach or Keys") return Area::beach;
    return Area::other;
}
inline uint32_t stable_weather(uint32_t before,uint32_t after,float blend) {
    if (!std::isfinite(blend) || blend<0 || blend>1) return 0;
    if (before==after || blend<=.20f) return before;
    return blend>=.80f ? after : 0;
}
struct Observation {
    int hour=-1, stars=-1;
    Sky sky=Sky::unknown;
    Area area=Area::other;
    bool worn_engine=false, fast=false;
    int period() const {
        if (hour<0 || hour>23) return 0;
        return hour<5 ? 4 : hour<12 ? 1 : hour<18 ? 2 : hour<22 ? 3 : 4;
    }
};
constexpr bool plausible_joke(int id) {
    // These bits sound like specific news but describe invented events. Other
    // situational jokes are reserved for their corresponding observations.
    switch(id) {
        case 5: case 33: case 61:
        case 1: case 4: case 9: case 19: case 27: case 36:
        case 70: case 71: case 84: case 98: return false;
        default:return true;
    }
}
inline bool studio_random(int n) {
    return n>=1 && n<=72 && n!=4 && n!=13 && n!=19 && n!=27 && n!=36 &&
        !(n>=38 && n<=48) && n!=53 && n!=56;
}
struct LocalDesk {
    bool just_cleared=false;
    unsigned alternate=0;
    int studio_joke() {
        if(!have)return 0;
        const int stars=std::min(current.stars,prev.stars);
        auto take=[&](int first,int count=1) {
            const unsigned start=alternate++ % count;
            for(int i=0;i<count;++i){
                int id=first+(start+i)%count;
                if(joke_times[id]>0 && elapsed-joke_times[id]<1000.)continue;
                joke_times[id]=elapsed;return id;
            }
            return 0;
        };
        if(stars>=3)return take(45,3);
        if(stars>0)return take(76,2);
        if(just_cleared && clear_age<=110 && prev.stars==0 && current.stars==0) {
            just_cleared=false; clear_pending=false;return take(78);
        }
        if(current.worn_engine && prev.worn_engine)return take(80);
        if(current.fast && prev.fast)return take(79);
        if(current.sky==prev.sky && current.sky==Sky::rain)return take(73);
        if(current.sky==prev.sky && current.sky==Sky::fog)return take(74);
        if(current.sky==prev.sky && current.sky==Sky::thunder)return take(75);
        if(current.period()==4 && current.area==Area::city)return take(27);
        if(current.period()==2 && current.sky==Sky::sun)return take(38);
        if(current.period()==3 && current.area==Area::city)return take(39);
        if(current.hour>=5 && current.hour<=7)return take(13);
        return 0;
    }
    Observation prev{}, current{};
    bool have=false, clear_pending=false, cleared_city=false;
    double elapsed=0, since_report=0, clear_age=0;
    int last_report=0, old_weather=0, recent=-1, police_announced=0;
    double weather_age=0;
    Area old_area=Area::other;
    std::array<double,101> last{};

    void reset() {*this={};}
    void advance(double dt) {
        dt=std::clamp(dt,0.,.25);
        elapsed+=dt; since_report+=dt; clear_age+=dt; weather_age+=dt;
        if(clear_age>120.) clear_pending=false;
        if(weather_age>90.) old_weather=0;
    }
    void lose_contact(){
        // Missing observations and long gaps never count as a cleared search.
        have=false;
        prev={}; current={}; recent=-1;
        just_cleared=clear_pending=false; old_weather=police_announced=0;
    }
    void observe(Observation o) {
        if(o.stars<0 || o.stars>6) o.stars=-1;
        prev=current;
        current=o;
        if(!have) {have=true; return;}
        if(o.stars<0) {recent=-1; clear_pending=false; police_announced=0;}
        if(o.stars>0 || o.stars<0) just_cleared=clear_pending=false;
        if(o.stars>0 && prev.stars>0) {
            recent=1;
            cleared_city=o.area==Area::city && prev.area==Area::city;
        } else if(o.stars==0 && prev.stars==0) {
            if(recent==1) {clear_pending=just_cleared=true; clear_age=0;}
            recent=0; police_announced=0;
        }
        if (o.area!=prev.area) old_weather=0;
        if(o.sky==Sky::thunder || (o.sky!=Sky::unknown && o.sky!=Sky::sun && o.sky!=Sky::fog && o.sky!=Sky::rain)) old_weather=0;
        if(o.area==prev.area && o.sky==prev.sky) {
            if(o.sky==Sky::rain || o.sky==Sky::fog) {
                old_area=o.area;
                old_weather=o.sky==Sky::rain ? -26 : -27;
                weather_age=0;
            }
        }
    }
    // IDs correspond to the offline local-001 ... local-030 recordings.
    int report(int minutes) {
        if (!have || current.area!=prev.area || elapsed<5. ||
            (last_report && since_report<60.*std::clamp(minutes,1,30))) return 0;
        const bool vc=current.area==Area::city;
        const int level=std::min(current.stars,prev.stars);
        int id=0;
        if(level>0) {
            const int severity=level>=3 ? 2 : 1;
            if(severity>police_announced) {
                police_announced=severity;
                id=(vc?22:11)+severity;
            }
        }
        if(!id && clear_pending && current.stars==0 && prev.stars==0) {
            just_cleared=clear_pending=false;
            id=(vc && cleared_city) ? 25 : 14;
        }
        if(!id && current.sky!=Sky::unknown && current.sky==prev.sky) {
            const int sky=int(current.sky);
            if (old_weather<0 && old_area==current.area && current.sky==Sky::sun) {
                id=-old_weather;
                old_weather=0;
            } else if(current.sky!=Sky::sun || (current.hour>=7 && current.hour<18)) {
                id=(vc && sky<=4 ? 18 : 4)+sky;
            }
        }
        const auto fresh=[&](int n){return n && (last[n]==0 || elapsed-last[n]>=1200.);};
        if(!fresh(id)) {
            const int period=current.period();
            id=period && period==prev.period() ? (vc?14:0)+period : 0;
        }
        if (!fresh(id)) id=current.area==Area::port ? 28 : current.area==Area::coast ? 29 :
                            current.area==Area::hills ? 30 : 0;
        if(!fresh(id)) return 0;
        last[id]=elapsed;
        last_report=id; since_report=0;
        return id;
    }
    int joke(bool nina_only=false){
        if(!have) return 0;
        auto take=[&](int n) {
            if (joke_times[n]>0 && elapsed-joke_times[n]<900.)return 0;
            joke_times[n]=elapsed; return n;
        };
        const int stars=std::min(current.stars,prev.stars);
        if(stars>=3) if(int id=take(98))return id;
        if(!nina_only && stars>0)for(int n:{4,19,84})if(int id=take(n))return id;
        if(current.worn_engine && prev.worn_engine)if(int id=take(70))return id;
        if(current.fast && prev.fast)if(int id=take(36))return id;
        if(current.sky==prev.sky && (current.sky==Sky::rain || current.sky==Sky::fog))if(int id=take(1))return id;
        if(!nina_only && current.area==Area::beach && prev.area==Area::beach)if(int id=take(9))return id;
        if(current.period()==4 && prev.period()==4)if(int id=take(27))return id;
        return 0;
    }
    std::array<double,101> joke_times{};
};
} // namespace fm::dj
