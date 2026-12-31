#pragma once
#include "mission_options.hpp"
#include <cstdint>
#include <cwchar>
namespace vice_rewind {
enum class Mission { unknown, free, active };
enum class Reason { clear, cutscene, disabled, unsupported, transition };
struct Gate{
    Mission last=Mission::unknown;
    uint64_t settle=0;
    Reason poll(uint64_t now,bool scene,Mission in,bool allow){
        // On a real mission boundary flush the existing history on both sides.
        // An unavailable flag must not create repeated false transitions.
        if(in!=Mission::unknown){
            if(last!=Mission::unknown && last!=in)settle=now+450;
            last=in;
        }
        if(scene)return Reason::cutscene;
        if(!allow && in==Mission::unknown)return Reason::unsupported;
        if(!allow && in==Mission::active)return Reason::disabled;
        return now<settle?Reason::transition:Reason::clear;
    }
};
struct Signal {
    HANDLE event=nullptr;
    bool blocked=true;
    bool start() {
        if(event)return true;
        wchar_t name[80]={};
        std::swprintf(name,80,L"Local\\ViceAirSceneV1-%lu",GetCurrentProcessId());
        event=CreateEventW(nullptr,TRUE,TRUE,name);
        if(event && !SetEvent(event)){close();return false;}
        return event!=nullptr;
    }
    void close(){
        if(event){CloseHandle(event);event=nullptr;}
        blocked=true;
    }
    bool apply(Reason reason){
        bool value=reason!=Reason::clear;
        if(!event)return false;
        if(value==blocked)return true;
        if(!(value?SetEvent(event):ResetEvent(event)))return false;
        blocked=value;
        return true;
    }
};
}