// Vice Rewind. GPL-3.0. One script fiber owns one car request. Never look
// for a second car once VISE has accepted a request for the first one.
#pragma once
#include <array>
#include <cstdint>

namespace traffic_request {
// History runs backwards. Don't spend all four fibers loading cars from
// the far end of a 15 s recording when the player might release in 1 s.
inline bool due(double from, double to, double cursor, double leadOut) {
    return from < cursor-leadOut && to >= cursor-2.0;
}
// Fibers share a single model reference, including an already-loaded model
// requested by another fiber. Never release one we did not request.
struct Models {
    struct Slot { uint64_t key=0; unsigned users=0; bool requested=false; };
    std::array<Slot,4> owners{};
    template<class H> bool acquire(H& host) {
        for (Slot& s:owners) if (s.users && s.key==host.key) { ++s.users;return true; }
        for (Slot& s:owners) if (!s.users) {
            s={host.key,1,!host.loaded()};
            if (s.requested) host.request();
            return true;
        }
        return false;
    }
    template<class H> void drop(H& host) {
        for (Slot& s:owners) if (s.users && s.key==host.key) {
            if (!--s.users) {
                if (s.requested) host.drop();
                s={};
            }
            return;
        }
    }
};
enum class End { ready,legacy,model,refused,failed,unknown,invalid,expired };
struct Counts {
    unsigned exact=0,legacy=0,model=0,refused=0,failed=0,unknown=0,invalid=0,expired=0;
    void add(End e) {
        switch(e) {
            case End::ready: ++exact;break;
            case End::legacy: ++legacy;break;
            case End::model: ++model;break;
            case End::refused: ++refused;break;
            case End::failed: ++failed;break;
            case End::unknown: ++unknown;break;
            case End::invalid: ++invalid;break;
            case End::expired: ++expired;break;
        }
    }
};
inline bool canRetry(End e) {
    return e==End::refused || e==End::failed || e==End::model || e==End::legacy;
}
template<class H> End run(H& host, Models& models) {
    if (!host.current()) return End::expired;
    if (!host.available()) { host.legacy(); return End::legacy; }
    if (!models.acquire(host)) return End::model;
    struct Ref { H& h;Models& m;~Ref(){m.drop(h);} } ref{host,models};
    // All waits yield just the calling generator, never the world/game tick.
    for (int n=0;!host.loaded();++n) {
        if (!host.current()) return End::expired;
        if (n>=75) return End::model;
        host.yieldFrame(false);
    }
    if (!host.current()) return End::expired;
    const uint32_t id=host.create();
    if (!id) return End::refused;
    // A pending ID is not cancellable. On an early release or new rewind
    // continue to collect just this result, at a reduced frequency, so its
    // car can be retired. There are at most four outstanding jobs, total.
    unsigned polls=0;
    bool late=false;
    for (;;) {
        host.yieldFrame(polls>=120);
        late |= !host.current() || polls>=120;
        const int state=host.result(id);
        if (state==1) { if(polls<120)++polls;continue; }
        host.release(id);
        if (state==3) return End::failed;
        if (state!=2) return End::unknown;
        if (!host.match()) {host.disown();return End::invalid;}
        if (late) {host.discard();return End::expired;}
        return End::ready;
    }
}
}
