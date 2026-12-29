// Local Vice Air / Tenet test. This history contains timestamps, never audio, track names or paths.
#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace vice_tenet {
using Clock = std::uint64_t;
struct Signal {
    unsigned phase=0, serial=0;
    Clock started=0, event=0;
    unsigned back=0;
};
enum class Route { none, local, spotify, web };
struct Key {
    Route route=Route::none;
    int feed=-1, station=-1, generation=-1;
    unsigned song=0;
    Clock session=0;
    bool operator==(const Key&) const = default;
};
struct Reading {
    Key key{};
    int position=-1;
    bool ok() const { return key.route!=Route::none && position>=0 && key.song!=0; }
};
enum class Action { quiet, start, seek, skip, cancel };
struct Decision {
    Action action=Action::quiet;
    int target=-1;
    const char* why="";
};

// Sample at ~12 Hz only on the game thread. Keep pre-rewind timestamps frozen
// until the actual cursor is available. No key polling, media calls or file I/O.
class Timeline {
    struct Sample { Clock time; int position; };
    std::array<Sample,224> history_{};
    // Hold the part before the chosen point until the source confirms the seek.
    // No audio or metadata. Avoid allocating on the game thread.
    struct Branch {
        std::array<Sample,224> prefix{};
        unsigned id=0, count=0;
        Clock event=0;
        int target=0;
        Key key{};
    } pending_;
    unsigned head_=0, size_=0, seen_=0, phase_=0;
    Clock began_=0, next_=0;
    Key song_{};
    bool eligible_=false;
    int startPosition_=-1;
    const char* interrupted_=nullptr;
    const Sample& last(unsigned age) const {
        return history_[(head_+history_.size()-age-1)%history_.size()];
    }
    void forget(){ size_=0; eligible_=false; }
    void sample(Clock now,const Reading& current) {
        if(!current.ok()){ forget(); return; }
        if(size_){
            const auto& prev=last(0);
            // A manual scrub, gap, repeat, or track change begins a fresh timeline.
            if(song_!=current.key || now<prev.time || now-prev.time>550 ||
               std::abs((long long)current.position-prev.position-(long long)(now-prev.time))>900)
                forget();
        }
        song_=current.key;
        history_[head_]={now,current.position};
        head_=(head_+1)%history_.size();
        if(size_<history_.size()) ++size_;
    }
    Decision finish(const Signal& sig,Clock now,const Reading& current) {
        if(interrupted_)return {Action::skip,-1,interrupted_};
        if(!eligible_ || !size_ || !current.ok() || current.key!=song_)return {Action::skip,-1,"source, route or playback changed"};
        if(sig.started!=began_ || sig.event<began_ || sig.event>now || now-sig.event>750 ||
           sig.back>16000 || sig.back<100 || sig.back>began_ ||
           sig.back>sig.event-began_+350)return {Action::skip,-1,"invalid or stale rewind"};
        // Position is anchored to what was playing before rewind. The external
        // app might have kept advancing throughout the entire button hold.
        if(startPosition_<0 || std::abs((long long)current.position-startPosition_-(long long)(now-began_))>1650)
            return {Action::skip,-1,"player jumped or stalled during rewind"};
        Clock targetTime=began_-sig.back;
        for(unsigned age=0;age<size_;++age){
            const auto& a=last(age);
            if(a.time>targetTime)continue;
            if(targetTime-a.time>500)break;
            int target=a.position+int(targetTime-a.time);
            if(age){
                const auto& b=last(age-1);
                if(b.time>a.time)
                    target=a.position+int(std::lround((b.position-a.position)*double(targetTime-a.time)/(b.time-a.time)));
            }
            if(target<0 || target>=current.position)return {Action::skip,-1,"not a backward seek"};
            return {Action::seek,target,"same song"};
        }
        return {Action::skip,-1,"insufficient continuous history"};
    }
public:
    // The publisher keeps its last finish packet latched until the next start.
    // Keep only that consumed edge across playback gates. Never retain song
    // history, a pending start, or a seek cooldown across the same boundary.
    void reset_playback() {
        pending_.id=0;
        if(phase_!=2) phase_=seen_=0;
        forget();
        head_=0;
        began_=next_=0;
        song_={};
        startPosition_=-1;
        interrupted_=nullptr;
    }
    // A valid receipt may arrive before the normal post-seek poll. If the
    // next start is already visible, anchor the final sample to the start
    // timestamp, never to a later render frame. No speculative seek.
    bool pending_receipt(unsigned id) const {
        return id && pending_.id==id && phase_==2 && seen_==id;
    }
    bool join_confirmed(unsigned id,const Signal& msg,Clock now,const Reading& r){
        auto& b=pending_;
        if(!pending_receipt(id))return false;
        const bool atStart=msg.phase==1 && msg.serial && msg.serial!=id &&
            msg.started>b.event && msg.started<=now && now-msg.started<=500;
        const bool latched=msg.phase==2 && msg.serial==id && msg.event==b.event;
        if(!(atStart || latched) || now<=b.event || now-b.event>1000 ||
           !r.ok() || r.key!=b.key || song_!=r.key ||
           std::abs((long long)r.position-b.target-(long long)(now-b.event))>250){
            b.id=0;
            return false;
        }
        const Clock end=atStart? msg.started:now;
        const int pos=r.position-int(now-end);
        if(pos<0){b.id=0;return false;}
        head_=size_=0;
        for(unsigned i=0;i<b.count;i++) history_[head_++]=b.prefix[i];
        history_[head_++]={b.event,b.target};
        history_[head_++]={end,pos};
        size_=head_;
        head_%=static_cast<unsigned>(history_.size());
        b.id=0;
        next_=now+80;
        return true;
    }
    Clock available() const {
        return size_>1 ? last(0).time-last(size_-1).time : 0;
    }
    bool due(const Signal& sig,Clock now) const {
        return sig.phase!=phase_ || sig.serial!=seen_ || now>=next_;
    }
    Decision tick(const Signal& sig,Clock now,const Reading& current){
        const bool edge=sig.phase!=phase_ || sig.serial!=seen_;
        if(!edge && now<next_) return {};
        next_=now+80;
        const bool completing=phase_==1 && seen_==sig.serial;
        if(edge) pending_.id=0;
        const unsigned previousPhase=phase_;
        phase_=sig.phase; seen_=sig.serial;
        if(sig.phase==1){
            if(edge){
                began_=sig.started;
                startPosition_=current.position;
                interrupted_=nullptr;
                eligible_=size_ && current.ok() && current.key==song_ && sig.serial &&
                    began_<=now && now-began_<=500 && last(0).time<=began_ && began_-last(0).time<=500 &&
                    std::abs((long long)current.position-last(0).position-(long long)(now-last(0).time))<=900;
                return {Action::start,-1,eligible_?"tracking":"no active same-track history"};
            }
            if(eligible_ && (!current.ok() || current.key!=song_ || now<began_ || now-began_>120000)){
                interrupted_=current.ok()?"song or player changed during hold":"playback interrupted during hold";
                eligible_=false;
            }
            return {};
        }
        if(sig.phase==2 && edge){
            Decision d=completing ? finish(sig,now,current) : Decision{Action::skip,-1,"no matching start"};
            if(d.action==Action::seek){
                auto& b=pending_;
                b.id=sig.serial; b.key=song_; b.event=sig.event; b.target=d.target; b.count=0;
                const Clock cut=began_-sig.back;
                const auto beginAge=(std::min)(size_,static_cast<unsigned>(history_.size()-2));
                for(unsigned i=beginAge;i>0;--i){
                    const auto& p=last(i-1);
                    if(p.time>=cut)break;
                    const Clock delta=cut-p.time;
                    if(delta<=16000 && p.position<=d.target)
                        b.prefix[b.count++]={sig.event-delta,p.position};
                }
            }
            forget(); // The old future never returns, even after confirmation.
            next_=now+(d.action==Action::seek?650:80);
            return d;
        }
        if(previousPhase==1 || sig.phase>2){forget();return {Action::cancel,-1,"cancelled"};}
        // Never join an old prefix across a gap, a different player, or
        // a different song, even if that player returns during verification.
        if(pending_.id && (!current.ok() || current.key!=pending_.key ||
           now<pending_.event || now-pending_.event>1000)) pending_.id=0;
        sample(now,current);
        return {};
    }
};
} // namespace vice_tenet
