#pragma once
#include "scene_boundary.hpp"
#include <vise/game_ui.hpp>
#include <cstddef>

namespace vice_rewind {
// Script thread only. Consume the public VISE mission flag, never script titles or objectives.
struct Reader {
    vise_gameui_api_v1 ui{};
    uint64_t retry=0;
    Mission sample(uint64_t now){
        if(!ui.ctx){
            if(now<retry)return Mission::unknown;
            retry=now+5000;
            using GetUi=int (VISE_CALL*)(void*, uint32_t);
            const auto core=GetModuleHandleW(L"vise_core.dll");
            auto get=core?reinterpret_cast<GetUi>(GetProcAddress(core,"vise_core_get_gameui_api")):nullptr;
            vise_gameui_api_v1 a{};
            if(!get||!get(&a,sizeof a)||a.version!=VISE_GAMEUI_API_VERSION||
                a.size<offsetof(vise_gameui_api_v1,mission_flag_get)+sizeof a.mission_flag_get||
                !a.ctx||!a.mission_flag_get)return Mission::unknown;
            ui=a;
        }
        int32_t on=-1;
        if(ui.mission_flag_get(ui.ctx,&on)!=VISE_OK||(on!=0 && on!=1)){
            ui={};retry=now+2000;return Mission::unknown;
        }
        return on?Mission::active:Mission::free;
    }
};
struct ScenePublisher {
    Reader reader;
    Gate gate;
    Signal signal;
    Mission last=Mission::unknown;
    Reason previous=Reason::transition;
    bool first=true;
    void close(){signal.close();reader={};gate={};first=true;}
    template<class Log> bool tick(uint64_t now,bool scene,Log log){
        Mission m=reader.sample(now);
        bool allow=mission_rewinds();
        Reason r=gate.poll(now,scene,m,allow);
        if(first||m!=last||r!=previous){
            if(first||m!=last)log("rewind: mission detection %s",
                m==Mission::active?"active":m==Mission::free?"free roam":"unavailable");
            log("rewind: %s",r==Reason::clear?"gameplay enabled":
                r==Reason::disabled?"disabled in missions":r==Reason::transition?"new gameplay boundary":
                r==Reason::unsupported?"unavailable without mission detection":"story scene held");
            last=m;previous=r;first=false;
        }
        return signal.apply(r) && r==Reason::clear;
    }
};
}