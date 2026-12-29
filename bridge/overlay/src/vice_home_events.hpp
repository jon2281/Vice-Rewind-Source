#pragma once
#include "vice_bubble.hpp"
#include <vise/game_ui.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vicehome {
// The plug-in builds against the older public SDK. The VISE 1.1 extension is
// appended to the same v1 table. Only request the prefix ending with poll.
// The build checks these two offsets against the runner's versioned headers.
using Watch=vise_status_t(VISE_CALL*)(void*,uint32_t,int32_t);
using Poll=vise_status_t(VISE_CALL*)(void*,uint32_t,uint32_t*);
using Fetch=int(VISE_CALL*)(void*,uint32_t);
struct SelectionApi {
    static constexpr std::size_t watchAt=offsetof(vise_gameui_api_v1,phone_overlay_set)+11*sizeof(void*);
    static constexpr std::size_t pollAt=watchAt+sizeof(Watch);
    static constexpr std::size_t want=pollAt+sizeof(Poll);
    static_assert(sizeof(void*)==8 && watchAt==728 && pollAt==736);
    void* ctx=nullptr;
    Watch watch=nullptr;
    Poll poll=nullptr;
    bool fetch(Fetch get,void* owner){
        *this={};
        alignas(void*) unsigned char bytes[want]{};
        if(!get || !owner || !get(bytes,sizeof bytes))return false;
        uint32_t size=0,version=0;
        std::memcpy(&size,bytes+offsetof(vise_gameui_api_v1,size),sizeof size);
        std::memcpy(&version,bytes+offsetof(vise_gameui_api_v1,version),sizeof version);
        if(size<want || version!=VISE_GAMEUI_API_VERSION)return false;
        std::memcpy(&ctx,bytes+offsetof(vise_gameui_api_v1,ctx),sizeof ctx);
        std::memcpy(&watch,bytes+watchAt,sizeof watch);
        std::memcpy(&poll,bytes+pollAt,sizeof poll);
        if(ctx!=owner || !watch || !poll){*this={};return false;}
        return true;
    }
};

// Only our three namespaced Select parameters are watched. No global app
// launch, stock app, Settings, notification, navigation or Back parameter.
struct TransportEvents {
    using Command=vicebubble::Command;
    static constexpr std::array<uint32_t,3> ids{0x502A2CA0u,0x82635BD5u,0x77289066u};
    static constexpr std::array<Command,3> commands{Command::previous,Command::play,Command::next};
    SelectionApi api{};
    unsigned held=0;
    uint64_t fill=0,clear=0,last=0,after=0,retry=0;
    bool primed=false;
    void release(){
        while(held){
            --held;
            if(api.watch && api.ctx)api.watch(api.ctx,ids[held],0);
        }
        primed=false;last=0;
    }
    bool start(uint64_t now){
        if(held==ids.size())return true;
        if(!api.ctx || !api.watch || !api.poll || now<retry)return false;
        for(auto id:ids){
            if(api.watch(api.ctx,id,1)!=VISE_OK){
                release();retry=now+3000;return false;
            }
            ++held;
        }
        return true;
    }
    // Never defer an action to the next app, song or home screen. A repeat
    // of one selection counts once. Conflicting choices cancel each other.
    Command sample(bool home,uint64_t gen,uint64_t cleared,uint64_t now){
        if(!home){release();return Command::none;}
        if(!start(now))return Command::none;
        const bool stale=!primed || fill!=gen || clear!=cleared || now<last || now-last>240;
        fill=gen;clear=cleared;last=now;primed=true;
        Command one=Command::none;
        int active=0;
        for(size_t i=0;i<ids.size();++i){
            uint32_t count=0;
            if(api.poll(api.ctx,ids[i],&count)!=VISE_OK){
                release();retry=now+3000;return Command::none;
            }
            if(count){one=commands[i];++active;}
        }
        if(stale || active!=1 || now<after)return Command::none;
        after=now+230;return one;
    }
};
}
