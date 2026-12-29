#pragma once
#include "radio_web.hpp"
#include "vice_transport.hpp"
#include <functional>
#include <mutex>

namespace fm::radio_web {
// One short-lived request per press. The screen renews the request while
// the same player is being selected. No COM calls while holding this lock.
enum class Outcome { none, starting, ready, missing, ambiguous, declined, timeout, cancelled };
struct Request {
    uint64_t serial=0, start=0, live=0;
    Binding owner{};
    Outcome status=Outcome::none;
    bool valid(uint64_t now) const {
        return serial && owner.pid && owner.created && now>=start &&
               now-start<vice_transport::Activation::maxWait && (now<live || now-live<1200);
    }
};
class LaunchBox {
    std::mutex mu;
    Request q{};
    std::atomic<bool> pending{false};
    uint64_t sequence=0;
public:
    uint64_t begin(Binding b,uint64_t now){
        std::lock_guard l(mu);
        if(!b.pid || !b.created || !now || (q.serial && q.valid(now)))return 0;
        q={++sequence,now,now,b,Outcome::starting};
        pending=true;
        return q.serial;
    }
    bool active() const {return pending.load();}
    Request snapshot(){
        std::lock_guard l(mu);return q;
    }
    bool waiting(uint64_t id,uint64_t now){
        std::lock_guard l(mu);
        return q.serial==id && q.status==Outcome::starting && q.valid(now);
    }
    Outcome poll(uint64_t id,uint64_t now){
        std::lock_guard l(mu);
        if(!id || q.serial!=id)return Outcome::cancelled;
        if(!q.valid(now)){q.status=Outcome::timeout;pending=false;}
        if(q.status==Outcome::starting)q.live=now;
        return q.status;
    }
    bool answer(uint64_t id,Outcome o,uint64_t now){
        std::lock_guard l(mu);
        if(q.serial!=id || q.status!=Outcome::starting || !q.valid(now))return false;
        q.status=o;pending=false;return true;
    }
    void end(uint64_t id,bool accept=false){
        std::lock_guard l(mu);
        if(id && q.serial==id){
            // Keep the disposition until the worker has released its lease.
            q.serial=0;q.status=accept ? Outcome::ready : Outcome::cancelled;
            pending=false;
        }
    }
};
inline LaunchBox launch;
// Cold start only. The dedicated browser may have a loaded song and no
// Windows session yet. Require its exact player bar, duration and Play button.
enum class Click { sent, unavailable, ambiguous, changed };
Click startLoadedPlayer(Binding b,const std::function<bool()>& stillAllowed) noexcept;
}
