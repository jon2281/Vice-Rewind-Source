// Simulate the existing scheduler and compare exact timetable positions.
// No game hooks. Heights below are synthetic, never a reconstruction of a live drive.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "traffic_motion.h"
#include "traffic_restore.h"
#include "rewind_policy.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <random>
using namespace traffic_motion;
static State point(double t,float x,float z) {
    State s{};
    s.isVehicle=true; s.t=t; s.pos.x=x; s.pos.z=z;
    return s;
}
struct Result { unsigned count=0, large=0, extras=0; float largest=0.0f, last=0.0f; };
static Result exercise(const Timeline::Track& track,unsigned stride,unsigned phase,bool useExtra,
                       unsigned frames=250, double length=10.0) {
    Result out;
    Totals totals;
    float z=track.back().pos.z;
    for(unsigned frame=1;frame<=frames;++frame) {
        Pass motion;
        const double cursor=length*(1.0-double(frame)/frames);
        const bool original=traffic_restore::due(frame,phase,stride,frame==frames);
        if (!original && (!useExtra || !motion.extra(false,true,z,track,cursor,totals))) continue;
        if (!original) ++out.extras;
        const auto s=Timeline::at(track,cursor);
        assert(s);
        const auto delta=std::fabs(s->pos.z-z);
        if(delta>0.5f) ++out.large;
        out.largest=(std::max)(out.largest,delta);
        z=s->pos.z; ++out.count;
        if(cursor==0.0) assert(z==track.front().pos.z);
    }
    out.last=z;
    assert(out.extras==totals.intermediate && out.last==track.front().pos.z);
    return out;
}
int main() {
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    Timeline::Track path;
    assert(!between(path,.1));
    path.push_back(point(0,0,0));assert(!between(path,.1));
    path.push_back(point(.25,1,2));
    assert(!between(path,.25) && !between(path,-.1) && !between(path,nan));
    assert(*between(path,0)==0 && *between(path,.125)==1);
    path.back().isVehicle=false;assert(!between(path,.1));path.back().isVehicle=true;
    path.front().rails=true;assert(!between(path,.1));path.front().rails=false;
    path.back().rails=true;assert(!between(path,.1));path.back().rails=false;
    path.back().pos.x=1000;assert(!between(path,.1));path.back().pos.x=1;
    path.back().t=3;assert(!between(path,.1));path.back().t=.25;
    path.back().pos.z=nan;assert(!between(path,.1));path.back().pos.z=2;
    path.push_back(point(.25,1,3));path.push_back(point(.5,1,4));
    assert(*between(path,.25)==3.0f);
    Totals total;
    Pass cap;
    assert(!cap.extra(false,false,0,path,.125,total));
    assert(!cap.extra(false,true,nan,path,.125,total));
    assert(!cap.extra(false,true,.99f,path,.125,total));
    for(unsigned i=0;i<25;i++) {
        assert(cap.extra(false,true,0,path,.125,total)==(i<Pass::maxMoves));
        assert(cap.extra(true,true,0,path,.125,total)==(i<Pass::maxChecks));
    }
    assert(total.waiting==25-Pass::maxChecks && total.sampled==Pass::maxMoves+1);
    assert(total.intermediate==Pass::maxMoves && total.earlyChecks==Pass::maxChecks);
    // A new pass has a new budget. An early repair waits for no ordinary slot.
    Pass next;
    assert(next.extra(true,true,0,path,.125,total));
    Shot camera{};
    assert(aheadRight(camera,{1,2,0}) && !aheadRight(camera,{-1,2,0}));
    assert(!aheadRight(camera,{1,-2,0}) && !aheadRight(camera,{nan,2,0}));
    camera.rot.z=1.57079633f;
    assert(aheadRight(camera,{-2,1,0}) && !aheadRight(camera,{-2,-1,0}));
    classify(total,true,true,false,false,true,true,true,true);
    classify(total,true,false,false,false,true,false,false,false);
    classify(total,true,true,false,true,true,true,false,true);
    classify(total,true,true,true,false,true,true,false,true);
    classify(total,true,false,false,false,false,false,false,false);
    assert(total.rightSteps==1 && total.rightDrift==1 && total.afterGap==1);
    assert(total.nearSteps==1 && total.distantSteps==1 && total.hiddenSteps==1 &&
           total.playerSteps==1 && total.unknownSteps==1);
    std::mt19937 gen(5319);
    std::uniform_real_distribution<float> r(-5.0f,5.0f);
    Timeline::Track uneven;
    for(unsigned i=0;i<=100;++i)uneven.push_back(point(i*.1,float(i),r(gen)));
    for(unsigned i=0;i<10000;++i) {
        const double cursor=i*.001;
        const auto z=between(uneven,cursor);
        assert(z && std::fabs(*z-Timeline::at(uneven,cursor)->pos.z)<.00001f);
    }
    Timeline::Track flat,slope;
    for(unsigned i=0;i<=40;++i) {
        flat.push_back(point(i*.25,4.0f*i,1.0f));
        slope.push_back(point(i*.25,4.0f*i,float(i)-20));
    }
    unsigned baseline=0,changed=0;
    float worstBefore=0,worstAfter=0;
    for(unsigned stride=1;stride<=4;++stride) for(unsigned phase=0;phase<stride;++phase) {
        const auto flat0=exercise(flat,stride,phase,false);
        const auto flat1=exercise(flat,stride,phase,true);
        assert(flat1.count==flat0.count && flat1.extras==0);
        const auto before=exercise(slope,stride,phase,false);
        const auto after=exercise(slope,stride,phase,true);
        assert(after.last==before.last && after.count==before.count+after.extras);
        assert(after.largest<=before.largest+0.001f && after.largest<=.321f);
        if (stride==1) assert(!after.extras);
        baseline+=before.large;changed+=after.large;
        worstBefore=(std::max)(worstBefore,before.largest);
        worstAfter=(std::max)(worstAfter,after.largest);
    }
    assert(baseline>0 && changed==0);
    // A real jump is retained and reaches its exact final height.
    Timeline::Track jump;
    for(unsigned i=0;i<=40;++i)jump.push_back(point(i*.25,float(i),i==20?5.0f:0.0f));
    assert(Timeline::at(jump,5.0)->pos.z==5.0f);
    assert(exercise(jump,4,1,true).large>0);
    assert(Timeline::at(jump,5.0)->pos.z==5.0f);
    // In mixed traffic no normal slot or full release may be delayed.
    // A spike visible on a real trajectory must not change the stored data.
    std::vector<Timeline::Track> paths;
    std::vector<float> heights;
    constexpr unsigned cars=128;
    for(unsigned car=0;car<cars;++car) {
        Timeline::Track pathForCar;
        const float grade=(car%4==0) ? 1.f : 0.f;
        for(unsigned k=0;k<=60;++k)
            pathForCar.push_back(point(k*.25,3.0f*k,grade*k+float(car)));
        heights.push_back(pathForCar.back().pos.z);
        paths.push_back(std::move(pathForCar));
    }
    unsigned slots=0, extraMoves=0, peakExtras=0;
    Totals busyStreet;
    vice_policy::Work load;
    for(unsigned frame=1;frame<=375;++frame) {
        const bool release=frame==375;
        const double now=15.0*(1.0-double(frame)/375);
        Pass pass;
        unsigned extraWork=0,done=0,due=0;
        load.add((frame%80<50)?6.0:2.0,1.0,release);
        for(unsigned car=0;car<cars;++car) {
            const unsigned stride=load.stride(car%3==0 ? 1600.f : car%3==1 ? 10000.f : 22500.f,
                                              car==0,80.f,130.f);
            const bool scheduled=traffic_restore::due(frame,car,stride,release);
            if (scheduled) ++due;
            if (!scheduled) {
                const bool repair=frame%25==0;
                if (!pass.extra(repair,true,heights[car],paths[car],now,busyStreet))continue;
                ++extraWork;
            }
            const auto exact=Timeline::at(paths[car],now);
            assert(exact);
            heights[car]=exact->pos.z;
            ++done;
            if(release) assert(heights[car]==paths[car].front().pos.z);
        }
        assert(done==due+extraWork && extraWork<=Pass::maxMoves+Pass::maxChecks);
        assert(!release || (done==cars && extraWork==0));
        peakExtras=(std::max)(peakExtras,extraWork);
        slots+=due; extraMoves+=extraWork;
    }
    assert(busyStreet.waiting>0 && busyStreet.earlyChecks>0 && busyStreet.intermediate>0);
    printf("Mixed 15s / %u vehicles: %u normal updates retained, %u extra, peak %u extra/pass, all final poses matched.\n",
        cars,slots,extraMoves,peakExtras);
    printf("PASS 10000 lookup comparisons, camera sides, release, capped extra work, flat paths, genuine jump retained.\n");
    printf("Synthetic slope at 25 passes/s over all phase offsets: steps >50cm %u -> %u, peak %.2f -> %.2f m\n",
           baseline,changed,worstBefore,worstAfter);
}
