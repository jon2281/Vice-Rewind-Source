#pragma once
#include "tenet_timeline.hpp"
#include "tenet_feedback.hpp"

namespace vice_tenet {
// Game thread only. One result per rewind, separate from the regular DJ rotation.
// A missing, denied or stale seek can never generate an affirmative cue.
class Reactions {
    Key player_{};
    Clock sent_=0,verified_=0,next_=0;
    unsigned id_=0,slot_=0;
    int target_=0;
public:
    enum class Outcome { none, confirmed, timeout, changed };
    void cancel(){ id_=0; sent_=verified_=0; cancel_restore(); }
    void begin(unsigned id,Clock now,const Key& key,int target){
        cancel();id_=id;sent_=now;player_=key;target_=target;
        await_restore(id);
    }
    bool pending()const{return id_ && !verified_;}
    unsigned receipt()const {
        return id_ && !verified_ && current_restore(id_) && confirmed.load()==id_ ? id_ : 0u;
    }
    Outcome observe(Clock now,const Reading& r){return observe(now,r,receipt());}
    Outcome observe(Clock now,const Reading& r,unsigned observed){
        if(!id_)return Outcome::none;
        if(now<sent_ || !r.ok() || r.key!=player_) {
            const bool pending=!verified_;
            cancel();return pending?Outcome::changed:Outcome::none;
        }
        if(!verified_){
            if(now-sent_>2400){cancel();return Outcome::timeout;}
            if(observed==id_ && current_restore(id_)){
                verified_=now;
                cancel_restore();
                return Outcome::confirmed;
            }
        }else if(now-verified_>13500 ||
            (now-verified_>=1800 && std::abs((long long)r.position-target_-static_cast<long long>(now-sent_))>1600)){
            cancel(); // Another manual seek, playback stall or an expired reaction.
        }
        return Outcome::none;
    }
    int take(Clock now,bool safe){
        if(!id_ || !verified_ || now<verified_)return 0;
        if(!safe || now<next_ || now-verified_>13500){cancel();return 0;}
        if(now-verified_<8000)return 0;
        cancel();
        next_=now+45000;
        slot_=slot_%4+1;
        return int(slot_);
    }
};
}
