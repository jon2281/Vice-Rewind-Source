// Local diagnostic. Flags only. No clips, words, speaker IDs, coordinates or mission details.
#pragma once
#include <array>
#include <cstdint>
#include <algorithm>

namespace vice_voice {
enum : unsigned { lead=1, participant=2, nearbyScript=4, nearbyAmbient=8, nearbyOther=16 };
struct Sample { double time=-1; unsigned flags=0; };
struct Window { unsigned start=0, target=0, crossed=0; bool targetKnown=false; };
class Trace {
    std::array<Sample,160> values_{};
    bool fresh_=false;
    std::size_t head_=0, count_=0;
    const Sample& last(std::size_t i) const { return values_[(head_+values_.size()-1-i)%values_.size()]; }
public:
    static constexpr double step=0.125;
    bool due(double t) const { return fresh_ || !count_ || t<last(0).time || t-last(0).time>=step; }
    void clear(){ head_=count_=0; fresh_=false; }
    void add(double t,unsigned flags){
        if(count_ && t<last(0).time) clear();
        fresh_=false;
        values_[head_]={t,flags};
        head_=(head_+1)%values_.size();
        count_=(std::min)(count_+1,values_.size());
    }
    Window read(double cursor,double start) const {
        Window w;
        bool first=true;
        for(std::size_t i=0;i<count_;++i){
            const auto& p=last(i);
            if(p.time>start) continue;
            if(first && start-p.time<=.24) w.start=p.flags;
            first=false;
            // First sample after release sees the updated nearby list. At a second
            // rewind to the same frame, allow up to one game tick of uncertainty.
            if(p.time>cursor && p.time-cursor<=.100001){
                w.targetKnown=true;
                w.target=p.flags;
            }
            if(p.time<=cursor){
                if(cursor-p.time<=.24){
                    w.targetKnown=true;
                    w.target=p.flags;
                    w.crossed|=p.flags;
                }
                break;
            }
            w.crossed|=p.flags;
        }
        return w;
    }
    void cut(double cursor){
        fresh_=true;
        while(count_ && last(0).time>=cursor){
            head_=(head_+values_.size()-1)%values_.size();
            --count_;
        }
    }
};
// Skip a silent participant tag or incidental chatter for the on-screen warning.
inline bool warn(unsigned flags) {return (flags & (lead|nearbyScript))!=0;}
struct PressHint {
    double alone=0, held=0;
    bool shown=false;
    bool step(bool key,bool lb,bool rb,double seconds,double together=.25,double threshold=.30){
        if(!lb && !rb) alone=0;
        else if(!lb || !rb) alone+=seconds;
        if(!key && !(lb && rb && alone<=together)){
            held=0;
            shown=false;
            return false;
        }
        held+=seconds;
        if(shown || (!key && held<threshold)) return false;
        shown=true;
        return true;
    }
};
inline bool limit(double cursor, double first){return cursor<=first+0.000001;}
} // namespace vice_voice