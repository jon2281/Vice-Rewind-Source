#pragma once
#include <cstdint>
namespace viceair {
// Diagnostics never cause a search, a pause or a new metadata read. Emit a
// reason only on a meaningful change. Do not log song or station names.
struct NewsTrace {
    enum class Reason { off, interface_busy, transport, retry, audio, spacing, waiting, tail, no_clock };
    Reason last=Reason::off;
    uint64_t after=0;
    int feed=-1;
    unsigned number=0;
    const char* explain(uint64_t now,int channel,unsigned seq,Reason reason) {
        if(reason==Reason::off){last=reason;after=0;return nullptr;}
        const bool track=feed!=channel || number!=seq;
        if(!track && reason==last)return nullptr;
        if(reason!=Reason::tail && now<after)return nullptr;
        last=reason;after=now+1500;feed=channel;number=seq;
        switch(reason){
        case Reason::interface_busy: return "waiting for phone, wheel, menu or controls";
        case Reason::transport: return "waiting after player input";
        case Reason::retry: return "cooldown after an earlier search";
        case Reason::audio: return "waiting for music without dialogue, DJ or rewind";
        case Reason::spacing: return "waiting for DJ spacing";
        case Reason::waiting: return "ready for natural song ending";
        case Reason::tail: return "song ending detected";
        case Reason::no_clock: return "no usable track position";
        default: return nullptr;
        }
    }
};
}
