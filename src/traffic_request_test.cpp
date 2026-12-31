#include "traffic_request.h"
#include <cassert>
#include <cstdio>
using namespace traffic_request;
struct Host {
    uint64_t key=0x123456789abcdef0ull;
    bool present=true,has=true,valid=true,deny=false;
    int loadedAt=-1,expires=-1,frames=0,slow=0,old=0,asks=0,drops=0,created=0;
    int pending=1,state=2,releases=0,checked=0,orphan=0,discarded=0;
    bool available() const {return present;}
    bool current() const {return expires<0 || frames<expires;}
    bool loaded() const {return has || (loadedAt>=0 && frames>=loadedAt);}
    void request(){++asks;}
    void drop(){++drops;}
    void yieldFrame(bool low){++frames;if(low)++slow;assert(frames<1700);}
    void legacy(){++old;}
    uint32_t create(){++created;assert(current() && loaded());return deny?0u:4711u;}
    int result(uint32_t id){assert(id==4711 && releases==0);return pending-->0?1:state;}
    void release(uint32_t id){assert(id==4711 && pending<0);++releases;}
    bool match(){++checked;return valid;}
    void disown(){++orphan;}
    void discard(){++discarded;}
};
int main(){
    Models models;
    Host h;
    assert(due(7,9,10,.6) && !due(1,3,10,.6) && !due(9.5,10,10,.6) && due(0,8,10,.6));
    assert(run(h,models)==End::ready && h.created==1 && h.releases==1 && h.checked==1 && !h.asks && !h.drops && !h.old);
    h={};h.has=false;h.loadedAt=12;
    assert(run(h,models)==End::ready && h.asks==1 && h.drops==1 && h.frames==14 && h.releases==1);
    h={};h.present=false;assert(run(h,models)==End::legacy && h.old==1 && !h.created);
    h={};h.deny=true;assert(run(h,models)==End::refused && !h.old && h.created==1 && !h.releases);
    h={};h.has=false;assert(run(h,models)==End::model && h.frames==75 && h.drops==1 && !h.created);
    h={};h.has=false;h.expires=3;assert(run(h,models)==End::expired && h.frames==3 && h.drops==1 && !h.created);
    h={};h.state=3;assert(run(h,models)==End::failed && h.releases==1 && !h.old && !h.checked);
    h={};h.state=0;assert(run(h,models)==End::unknown && h.releases==1 && !h.old && !h.checked);
    h={};h.valid=false;assert(run(h,models)==End::invalid && h.orphan==1 && !h.discarded);
    h={};h.pending=45;h.expires=2;
    assert(run(h,models)==End::expired && h.releases==1 && h.discarded==1 && h.frames==46);
    h={};h.pending=460;
    assert(run(h,models)==End::expired && h.releases==1 && h.discarded==1 && h.slow==341);
    h={};h.has=false;
    assert(models.acquire(h) && models.acquire(h) && h.asks==1);
    models.drop(h);assert(!h.drops);models.drop(h);assert(h.drops==1);
    for(auto& s:models.owners)assert(!s.users);
    assert(canRetry(End::refused) && !canRetry(End::expired) && !canRetry(End::invalid) && !canRetry(End::unknown));
    for (int cutoff=1;cutoff<=150;++cutoff) {
        h={};h.expires=cutoff;h.pending=100;
        const bool live=cutoff>101;
        assert(run(h,models)==(live?End::ready:End::expired));
        assert(h.releases==1 && h.discarded==int(!live) && h.created==1 && !h.old);
    }
    std::puts("PASS car request, release, refusal, cancellation, shared models, driver handoff timing");
}
