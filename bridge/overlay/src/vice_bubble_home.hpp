#pragma once
#include "vice_bubble.hpp"
#include "vice_home_events.hpp"
#include "vice_home_text.hpp"
#include <vise/game_ui.hpp>
#include <cstddef>
namespace vicebubble {
struct Home {
    uint64_t fill=0,clear=0;
    bool notification=false;
    bool gate(const vise_gameui_api_v1& a)const{
        int32_t on=0;
        if(!a.ctx || a.size<offsetof(vise_gameui_api_v1,phone_screen_state)+sizeof a.phone_screen_state ||
           !a.phone_is_open || !a.phone_grid_snapshot || !a.phone_call_state || !a.phone_screen_state ||
           a.phone_is_open(a.ctx,&on)!=VISE_OK || !on)return false;
        vise_gameui_phone_call_info_t call{};call.size=sizeof call;
        if(a.phone_call_state(a.ctx,&call)!=VISE_OK || call.is_on_call ||
           call.state==VISE_GAMEUI_PHONE_CALL_RINGING || call.state==VISE_GAMEUI_PHONE_CALL_CONNECTED)return false;
        return true;
    }
    bool read(const vise_gameui_api_v1& a,bool grid,bool row=false){
        if(!gate(a))return false;
        vise_gameui_phone_state_v1 state{};state.size=sizeof state;
        if(a.phone_screen_state(a.ctx,&state)!=VISE_OK || !state.home_active || state.home_fill_active ||
           state.native_overlay_busy || state.overlay_token)return false;
        if(!grid)return fill==state.home_fill_generation && clear==state.home_clear_generation;
        vise_gameui_phone_grid_v1 g{};g.size=sizeof g;
        if(a.phone_grid_snapshot(a.ctx,&g)!=VISE_OK || !g.inputs_enabled || !g.count ||
           g.count>VISE_GAMEUI_PHONE_HOME_MAX)return false;
        // A native button is outside the icon grid and has no app index.
        // Only the namespaced Select event may use this exception.
        if(g.focused_index<0){
            if(!row || g.focused_index!=-1)return false;
        }else if(uint32_t(g.focused_index)>=g.count || !g.tiles[g.focused_index].enabled)return false;
        notification=false;
        for(uint32_t i=0;i<g.count;++i)
            notification|=g.tiles[i].enabled && g.tiles[i].notification_visible;
        fill=state.home_fill_generation;clear=state.home_clear_generation;
        return true;
    }
};
struct Identity {
    std::string title,artist;
    bool web=false,playing=false;
    int feed=0;
    uint64_t session=0;
    unsigned song=0;
    bool operator==(const Identity&)const=default;
};
} // namespace vicebubble
