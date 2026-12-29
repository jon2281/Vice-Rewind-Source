#pragma once
#include <cstdint>
#include <algorithm>
#include <optional>

namespace viceair {
// Turn on only the already-tuned Custom radio, once per genuine entry.
// Never change stations, start a motor, send keypresses or change radio volume.
struct EntryPower {
    enum class Check { wait, parked, ready, other, passenger, alreadyOn };
    enum class Event { none, armed, engineOff, requested, refused, fault, confirmed, unconfirmed, cancelled };
    struct Sample {
        uint64_t now=0;
        bool onFoot=false;      // valid character, no vehicle at all
        bool inVehicle=false;
        bool entering=false;
        bool automatic=false;
        bool powered=false;
        bool custom=false;
        bool otherStation=false;
        bool block=false;      // e.g. wheel, dialogue, menu, load, or rewind
        bool manual=false;     // a deliberate input wins for the rest of the entry
    };
    bool disabled=false;
    void reset(){
        const bool faulted=disabled;
        *this=EntryPower{};
        disabled=faulted;
    }
    template<class Inspect,class TurnOn>
    Event tick(const Sample& f,Inspect inspect,TurnOn turnOn){
        if(disabled)return Event::none;
        const auto now=f.now;
        if(!f.inVehicle){
            pending=false;verifying=false;stable=0;
            if(!f.onFoot || f.block){footSince=0;armedFoot=false;}
            else if(!footSince)footSince=now;
            else if(now>=footSince && now-footSince>=250)armedFoot=true;
            return Event::none;
        }
        const bool realEntry=f.entering && armedFoot;
        armedFoot=false;footSince=0;
        if(f.entering){
            pending=realEntry && f.automatic && !f.powered && !f.manual;
            verifying=false;warnedParked=false;stable=0;started=now;next=now+180;
            return pending?Event::armed:Event::none;
        }
        if(verifying){
            if(f.powered && f.custom){verifying=false;return Event::confirmed;}
            if(f.otherStation || now<started || now-started>2000){verifying=false;return Event::unconfirmed;}
            return Event::none;
        }
        if(!pending)return Event::none;
        if(!f.automatic || f.powered || f.manual || f.otherStation || now<started || now-started>30000){
            pending=false;return f.powered?Event::none:Event::cancelled;
        }
        // Unknown seating expires after 30 s. A driver positively confirmed
        // parked may start the motor much later. Check at most twice a second
        // while parked. A single delayed frame never qualifies as stable.
        if(f.block || !f.custom){stable=0;return Event::none;}
        if(now<next)return Event::none;
        if(now-next>350)stable=0;
        next=now+100;
        auto r=inspect();
        if(r!=Check::ready){
            stable=0;
            if(r==Check::other || r==Check::passenger || r==Check::alreadyOn){
                pending=false;return r==Check::alreadyOn?Event::none:Event::cancelled;
            }
            next=now+250;
            if(r==Check::parked){
                started=now;next=now+500;
                if(!warnedParked){warnedParked=true;return Event::engineOff;}
            }
            return Event::none;
        }
        if(!stable){stable=now;return Event::none;}
        if(now-stable<300)return Event::none;
        pending=false; // consume even if the game refuses, never hammer it
        const std::optional<bool> ok=turnOn();
        if(!ok.has_value()){disabled=true;return Event::fault;}
        if(!*ok)return Event::refused;
        verifying=true;started=now;return Event::requested;
    }
    static const char* message(Event e){
        switch(e){
        case Event::armed:return "entry detected, checking radio power";
        case Event::engineOff:return "seated, waiting for engine";
        case Event::requested:return "requested Custom power on";
        case Event::confirmed:return "Custom power confirmed";
        case Event::refused:return "game declined power, no retry this entry";
        case Event::fault:return "power call unavailable, disabled until restart";
        case Event::unconfirmed:return "power not confirmed, leaving radio alone";
        case Event::cancelled:return "entry cancelled, leaving radio alone";
        default:return nullptr;
        }
    }
private:
    bool pending=false,verifying=false,armedFoot=false,warnedParked=false;
    uint64_t footSince=0,started=0,next=0,stable=0;
};
} // namespace viceair
