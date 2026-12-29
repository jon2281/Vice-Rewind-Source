#pragma once
#include "vice_phone_draw.hpp"
#include <vise/game_ui.hpp>
#include <windows.h>
#include <xinput.h>
#include "vice_theme.hpp"
#include "vice_favorites.hpp"
#include "vice_playlist_page.hpp"
#include <atomic>
#include <mutex>
#include <cstdint>

namespace fm {
bool phone_cover(const std::shared_ptr<const CoverImage>&,float,float,float,float);
}
namespace vicephone {
inline bool fresh(uint64_t scan,uint64_t now){return (scan>>2)!=0 && now>=(scan>>2) && now-(scan>>2)<2000;}
inline bool ready(uint64_t scan,bool from_web){return (scan & (from_web?1u:2u))!=0;}
enum class Action { none, open, close, play, next, previous, change, theme, options, shuffle, repeat, heart, eraseSaved, addMix, exportList, chooseMix, search, replay };
struct Keys {
    bool armed=false;
    unsigned prior=0;
    uint64_t last=0;
    Action read(unsigned buttons, uint64_t now) {
        constexpr unsigned mask=XINPUT_GAMEPAD_Y|XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_RIGHT|XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_DPAD_DOWN|XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_B|
            XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
        const auto pressed=buttons & ~prior & mask;
        prior=buttons;
        if(!armed){armed=!(buttons&mask);return Action::none;}
        if(pressed & XINPUT_GAMEPAD_B) return Action::close;
        if(!pressed || (pressed & (pressed-1)) || now-last<180)return Action::none;
        last=now;
        if(pressed==XINPUT_GAMEPAD_Y)return Action::search;
        if(pressed==XINPUT_GAMEPAD_DPAD_LEFT)return Action::chooseMix;
        if(pressed==XINPUT_GAMEPAD_DPAD_RIGHT)return Action::heart;
        if(pressed==XINPUT_GAMEPAD_DPAD_UP)return Action::options;
        if(pressed==XINPUT_GAMEPAD_DPAD_DOWN)return Action::theme;
        if(pressed==XINPUT_GAMEPAD_X)return Action::change;
        if(pressed==XINPUT_GAMEPAD_A)return Action::play;
        return pressed==XINPUT_GAMEPAD_LEFT_SHOULDER?Action::previous:Action::next;
    }
};
// D-pad Up opens controls. A nested Back goes to the sleeve without releasing the handset.
struct Navigator {
    bool menu=false;
    Row row=Row::transport;
    bool library=false,confirmRemove=false;
    unsigned playlist=0,mix=1,cursor=0;
    bool searching=false;
    std::string query,original;
    size_t beforeSearch=0;
    static constexpr const char* alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    size_t index=0;
    Action route(Action act,bool youtube,size_t total=0){
        if(library){
            if(searching){
                if(act==Action::close){searching=false;query=original;index=beforeSearch;}
                if(act==Action::search)searching=false;
                if(act==Action::options)cursor=(cursor+30)%36;
                if(act==Action::theme)cursor=(cursor+6)%36;
                if(act==Action::heart)cursor=cursor/6*6+(cursor+1)%6;
                if(act==Action::chooseMix)cursor=cursor/6*6+(cursor+5)%6;
                if(act==Action::play && query.size()<30)query+=alphabet[cursor];
                if(act==Action::change && !query.empty())query.pop_back();
                return Action::none;
            }
            if(act==Action::search){
                confirmRemove=false;searching=true;original=query;beforeSearch=index;index=0;cursor=0;
                return Action::none;
            }
            if(act==Action::close){
                if(confirmRemove)confirmRemove=false;
                else if(!query.empty()){query.clear();index=0;}
                else library=false;
                return Action::none;
            }
            if(act==Action::play){
                if(confirmRemove){confirmRemove=false;return index<total?Action::eraseSaved:Action::none;}
                return index<total?Action::replay:Action::none;
            }
            confirmRemove=false;
            if(act==Action::heart && index<total)confirmRemove=true;
            if(act==Action::previous || act==Action::next){
                playlist=(playlist+(act==Action::next?1:3))%4;index=0;
            }
            if(act==Action::options && index)--index;
            if(act==Action::theme && index+1<total)++index;
            if(!playlist && act==Action::change && index<total)return Action::addMix;
            if(!playlist && act==Action::chooseMix)mix=mix%3+1;
            return Action::none;
        }
        if(act==Action::chooseMix || act==Action::search)return Action::none;
        if(!menu){
            if(act!=Action::options)return act;
            menu=true;row=Row::transport;
            return Action::none;
        }
        if(act==Action::close){menu=false;return Action::none;}
        if(act==Action::options || act==Action::theme){
            constexpr int n=int(Row::count);
            row=Row((int(row)+(act==Action::theme?1:n-1))%n);
            return Action::none;
        }
        if(act==Action::heart)return Action::none;
        if(act!=Action::play)return act;
        switch(row){
            case Row::youtube:
            case Row::spotify:
                if(youtube==(row==Row::youtube)){menu=false;return Action::none;}
                return Action::change;
            case Row::transport:return Action::play;
            case Row::previous:return Action::previous;
            case Row::next:return Action::next;
            case Row::shuffle:return Action::shuffle;
            case Row::repeat:return Action::repeat;
            case Row::theme:return Action::theme;
            case Row::exportPage:return Action::exportList;
            case Row::saved:query.clear();library=true;playlist=0;index=0;confirmRemove=false;return Action::none;
            default:return Action::none;
        }
    }
};
// Rebuild only when a user edits the query, switches lists or changes a favorite.
struct Matches {
    std::string query;
    std::vector<size_t> ids;
    unsigned playlist=99;
    size_t revision=0;
    static std::string key(const std::string& text){
        std::string result;
        for(unsigned char c:text){
            if(c>='a' && c<='z')c-=32;
            if((c>='A' && c<='Z') || (c>='0' && c<='9'))result+=char(c);
        }
        return result;
    }
    void update(const Navigator& nav,const std::vector<Favorite>& items,size_t rev){
        if(revision==rev && nav.playlist==playlist && nav.query==query)return;
        ids.clear();query=nav.query;revision=rev;playlist=nav.playlist;
        for(size_t i=0;i<items.size();++i)
            if(query.empty() || key(items[i].title).find(query)!=std::string::npos ||
               key(items[i].artist).find(query)!=std::string::npos)ids.push_back(i);
    }
};
// Selection, ownership and transport are handled only on the game script tick.
struct Panel {
    static constexpr uint32_t token=0x56415234;
    vise_gameui_api_v1 api{};
    const vise_host_api_v1 *host=nullptr;
    uint64_t picture=0, retry=0, refresh=0, note_end=0, launch=0;
    uint32_t tile=0;
    int slot=-1;
    Navigator nav;
    bool opened=false,disabled=false;
    unsigned attempts=0;
    Keys keys;
    unsigned select_prev=0;
    bool pending_fill=false;
    uint64_t pending_until=0, generation=0, clear_gen=0, last_back=0, paused_since=0;
    const char *reason="idle";
    bool fallback=false,protectedSelect=false;
    uint64_t unavailableSince=0;
    View view;
    std::string message;
    std::atomic<uint64_t> updated{0};
    bool bind(const vise_host_api_v1* h){
        if(!h || h->abi_major!=1 || h->abi_minor<4 ||
           h->size<offsetof(vise_host_api_v1,invoke_native)+sizeof h->invoke_native ||
           !h->invoke_native || !h->query_capability)return false;
        int32_t cap=0;
        if(h->query_capability(h->ctx,{"natives",7},&cap)!=VISE_OK || !cap)return false;
        host=h;
        return true;
    }
    void close(const char* why="shutdown"){
        reason=why; pending_until=0; pending_fill=false; paused_since=0;
        unavailableSince=0;
        updated.store(0);
        if(opened && api.ctx && api.phone_overlay_set)
            api.phone_overlay_set(api.ctx,token,0,nullptr);
        opened=false; nav={}; view={}; keys={}; slot=-1; message.clear(); note_end=0;
    }
    void stop(){
        close();
        host=nullptr;
        if(tile && api.phone_app_remove)api.phone_app_remove(api.ctx,tile);
        if(picture && api.picture_release)api.picture_release(api.ctx,picture);
        tile=0;picture=0;api={};
    }
    template<class Log> bool prepare(uint64_t now,Log log){
        if(!host || disabled)return false;
        if(tile)return true;
        if(now<retry)return false;
        retry=now+5000;
        if(!api.ctx){
            using Fetch=int (VISE_CALL*)(void*,uint32_t);
            auto mod=GetModuleHandleW(L"vise_core.dll");
            auto fetch=mod?reinterpret_cast<Fetch>(GetProcAddress(mod,"vise_core_get_gameui_api")):nullptr;
            vise_gameui_api_v1 a{};
            if(!fetch || !fetch(&a,sizeof a) || !a.ctx || a.version!=VISE_GAMEUI_API_VERSION ||
               a.size<offsetof(vise_gameui_api_v1,phone_overlay_set)+sizeof a.phone_overlay_set ||
               !a.picture_load||!a.picture_release||!a.phone_app_add||!a.phone_app_remove||
               !a.phone_app_poll||!a.phone_screen_state||!a.phone_overlay_set||!a.picture_rgba||
               !a.phone_is_open||!a.phone_call_state){
                if(!attempts++)log("vice-phone: waiting for compatible phone API");
                return false;
            }
            api=a;
        }
        if(!picture){
            const auto s=api.picture_load(api.ctx,"vice-air/vice-air.png","vice_air_record_01",&picture);
            if(s!=VISE_OK || !picture){
                picture=0;
                if(attempts++<3)log("vice-phone: waiting for tile icon (%d)",int(s));
                return false;
            }
        }
        uint32_t id=0;
        const auto s=api.phone_app_add(api.ctx,"vice_air_radio","Vice Air",picture,&id);
        if((s==VISE_OK || s==VISE_ERR_UNAVAILABLE) && id){
            tile=id;log("vice-phone: registered Vice Air tile (status %d)",int(s));return true;
        }
        if(attempts++<3)log("vice-phone: tile registration unavailable (%d)",int(s));
        return false;
    }
    void note(std::string s,uint64_t now){
        message=std::move(s);note_end=now+1900;refresh=0;
    }
    enum class Focus { unknown, ours, other };
    // Script thread only. After Back, VISE can lose the selection event while
    // the game still shows the correct title over the highlighted icon.
    Focus selected(int& at) const {
        vise_gameui_phone_app_v1 app{};
        if(api.phone_selected_app && api.phone_selected_app(api.ctx,&app)==VISE_OK){
            if(!app.custom || app.locked || app.id!=tile)return Focus::other;
            at=int(app.slot);
            return Focus::ours;
        }
        vise_gameui_phone_grid_v1 grid{};grid.size=sizeof grid;
        if(!api.phone_grid_snapshot || api.phone_grid_snapshot(api.ctx,&grid)!=VISE_OK ||
           !grid.inputs_enabled || grid.focused_index<0 ||
           grid.count>VISE_GAMEUI_PHONE_HOME_MAX || uint32_t(grid.focused_index)>=grid.count)
            return Focus::unknown;
        const auto& item=grid.tiles[grid.focused_index];
        if(!item.enabled || item.app_id!=tile)return Focus::other;
        at=grid.focused_index;
        return Focus::ours;
    }
    // A screen can still name the app from the previous frame. Only claim
    // the accept action when the currently visible grid independently says
    // our enabled icon is selected. Never swallow Back or app navigation.
    bool protectAccept(bool allowed,bool focused,unsigned pad) const{
        if(!allowed || !focused || !tile || opened || !api.ctx ||
           !api.phone_is_open || !api.phone_grid_snapshot || !api.phone_screen_state ||
           !api.phone_call_state || (pad&(XINPUT_GAMEPAD_B|XINPUT_GAMEPAD_DPAD_LEFT|
                XINPUT_GAMEPAD_DPAD_RIGHT|XINPUT_GAMEPAD_DPAD_DOWN|XINPUT_GAMEPAD_DPAD_UP)))return false;
        int32_t open=0;
        if(api.phone_is_open(api.ctx,&open)!=VISE_OK || !open)return false;
        vise_gameui_phone_state_v1 s{};s.size=sizeof s;
        if(api.phone_screen_state(api.ctx,&s)!=VISE_OK || !s.home_active || s.home_fill_active ||
           s.overlay_token || s.native_overlay_busy ||
           s.focused_app_kind==VISE_GAMEUI_PHONE_FOCUS_STOCK_APP ||
           (s.focused_app_kind==VISE_GAMEUI_PHONE_FOCUS_VISE_APP && s.focused_app_id!=tile) ||
           (s.focused_tile_id && s.focused_tile_id!=tile))return false;
        vise_gameui_phone_grid_v1 g{};g.size=sizeof g;
        if(api.phone_grid_snapshot(api.ctx,&g)!=VISE_OK || !g.inputs_enabled || g.focused_index<0 ||
           g.count>VISE_GAMEUI_PHONE_HOME_MAX || uint32_t(g.focused_index)>=g.count ||
           (s.focused_slot>=0 && s.focused_slot!=g.focused_index))return false;
        const auto& icon=g.tiles[g.focused_index];
        if(!icon.enabled || icon.app_id!=tile)return false;
        vise_gameui_phone_app_v1 a{};
        if(api.phone_selected_app && api.phone_selected_app(api.ctx,&a)==VISE_OK &&
           (!a.custom || a.locked || a.id!=tile || int(a.slot)!=g.focused_index))return false;
        vise_gameui_phone_call_info_t c{};c.size=sizeof c;
        return api.phone_call_state(api.ctx,&c)==VISE_OK && !c.is_on_call &&
            c.state!=VISE_GAMEUI_PHONE_CALL_RINGING && c.state!=VISE_GAMEUI_PHONE_CALL_CONNECTED;
    }
    Action poll(bool allowed,unsigned pad,uint64_t now,bool focused=true,bool transportOwned=false){
        if(!tile)return Action::none;
        // A held Shift must not swallow an independent controller or Enter tap.
        // Track releases even with the phone closed or the game unfocused.
        const unsigned select=(pad&XINPUT_GAMEPAD_A) |
            ((GetAsyncKeyState(VK_RETURN)&0x8000)?1u:0u) |
            ((GetAsyncKeyState(VK_SPACE)&0x8000)?2u:0u) |
            ((GetAsyncKeyState(VK_SHIFT)&0x8000)?4u:0u);
        const bool edge=(select & ~select_prev) && focused && allowed;
        select_prev=select;
        uint32_t event=0;
        const bool pressed=api.phone_app_poll(api.ctx,tile,&event)==VISE_OK && event==tile;
        // Consume the physical edge and any paired tile pulse together.
        if(transportOwned && !opened){pending_until=0;pending_fill=false;return Action::none;}
        if(!opened && !pressed && !edge && !pending_until)return Action::none;
        vise_gameui_phone_state_v1 s{};s.size=sizeof s;
        vise_gameui_phone_call_info_t call{};call.size=sizeof call;
        int32_t on=0;
        const auto handset=allowed?api.phone_is_open(api.ctx,&on):VISE_ERR_UNAVAILABLE;
        const auto state=handset==VISE_OK && on?api.phone_screen_state(api.ctx,&s):VISE_ERR_UNAVAILABLE;
        if(!allowed || handset!=VISE_OK || !on || state!=VISE_OK || !s.home_active){
            // A missed status sample is not a close. Allow a short gap on
            // launch, without re-opening a dismissed phone or issuing input.
            if(opened && allowed && focused && now>=launch && now-launch<=450 &&
               (handset==VISE_ERR_UNAVAILABLE || (handset==VISE_OK && on && state==VISE_ERR_UNAVAILABLE))){
                if(!unavailableSince)unavailableSince=now;
                if(now>=unavailableSince && now-unavailableSince<85){keys={};return Action::none;}
            }
            if(opened || pending_until || pressed)close(!allowed?"menu or player unavailable":
                handset!=VISE_OK?"phone status lost":!on?"handset lowered":
                state!=VISE_OK?"home status lost":"left home");
            return Action::none;
        }
        unavailableSince=0;
        if(api.phone_call_state(api.ctx,&call)==VISE_OK &&
           (call.is_on_call || call.state==VISE_GAMEUI_PHONE_CALL_RINGING ||
            call.state==VISE_GAMEUI_PHONE_CALL_CONNECTED)){
            close("call");return Action::none;
        }
        const bool other=s.overlay_token && s.overlay_token!=token;
        if(other || (s.native_overlay_busy && !s.overlay_token)){
            close("another app");return Action::none;
        }
        // Screen state reports the overlay owner while active, but still exposes
        // the underlying tile. Never put the player over Settings or another app.
        if(s.focused_app_kind==VISE_GAMEUI_PHONE_FOCUS_STOCK_APP ||
           (s.focused_app_kind==VISE_GAMEUI_PHONE_FOCUS_VISE_APP && s.focused_app_id!=tile) ||
           (s.focused_tile_id && s.focused_tile_id!=tile)){
            close("different app selected");return Action::none;
        }
        // A launch is consumed once. The exact fill it arrived in increments
        // generation on completion. A new clear or any later fill invalidates it.
        const bool finishing=pending_until && pending_fill && !s.home_fill_active &&
            s.home_fill_generation==generation+1 && clear_gen==s.home_clear_generation;
        if(finishing){generation=s.home_fill_generation;pending_fill=false;}
        const bool rebuilt=generation!=s.home_fill_generation || clear_gen!=s.home_clear_generation ||
            (s.home_fill_active && !pending_fill);
        if((opened || pending_until) && rebuilt){
            close("home rebuilt");
            if(!pressed && !edge)return Action::none;
        }
        if(!opened){
            if((pad&XINPUT_GAMEPAD_B) || (GetAsyncKeyState(VK_BACK)&0x8000)){
                close("back");return Action::none;
            }
            if(last_back && now-last_back<280 && !edge)return Action::none;
            if(pending_until && now>pending_until)close("launch expired");
            if(!pressed && !edge && !pending_until)return Action::none;
            int at=s.focused_slot;
            const auto focus=s.home_fill_active?Focus::unknown:selected(at);
            if(focus==Focus::other || (pending_until && slot>=0 && at>=0 && slot!=at)){
                close("selection changed");return Action::none;
            }
            if(!pending_until){
                if(!pressed && focus!=Focus::ours)return Action::none;
                generation=s.home_fill_generation;clear_gen=s.home_clear_generation;
                pending_until=now+1250;fallback=!pressed;slot=at;pending_fill=s.home_fill_active!=0;
            }
            if(pressed)fallback=false;
            if(s.home_fill_active || !focused || (fallback && focus!=Focus::ours))return Action::none;
            if(s.overlay_token!=token && api.phone_overlay_set(api.ctx,token,1,"Vice Air")!=VISE_OK){
                reason="claim deferred";return Action::none;
            }
            opened=true;slot=at;keys={};launch=now;refresh=0;pending_until=0;pending_fill=false;
            return Action::open;
        }
        if(s.overlay_token!=token || (slot>=0 && s.focused_slot>=0 && slot!=s.focused_slot)){
            close(s.overlay_token!=token?"ownership lost":"selection moved");return Action::close;
        }
        if(!focused){
            if(!paused_since)paused_since=now;
            keys={};updated.store(0);
            return Action::none;
        }
        if(paused_since){
            int at=s.focused_slot;
            if(selected(at)==Focus::other || (slot>=0 && at>=0 && slot!=at)){
                close("selection changed");return Action::close;
            }
            paused_since=0;refresh=0;keys={};
        }
        if((GetAsyncKeyState(VK_BACK)|GetAsyncKeyState('R'))&0x8000)pad|=XINPUT_GAMEPAD_B;
        if(GetAsyncKeyState('J')&0x8000)pad|=XINPUT_GAMEPAD_LEFT_SHOULDER;
        if(GetAsyncKeyState('L')&0x8000)pad|=XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if((GetAsyncKeyState('K')|GetAsyncKeyState(VK_RETURN))&0x8000)pad|=XINPUT_GAMEPAD_A;
        if(((nav.menu?0:GetAsyncKeyState('M'))|GetAsyncKeyState(VK_UP))&0x8000)pad|=XINPUT_GAMEPAD_DPAD_UP;
        if(((nav.menu?0:GetAsyncKeyState('T'))|GetAsyncKeyState(VK_DOWN))&0x8000)pad|=XINPUT_GAMEPAD_DPAD_DOWN;
        if(nav.library && (GetAsyncKeyState('U')&0x8000))pad|=XINPUT_GAMEPAD_Y;
        if(GetAsyncKeyState(VK_LEFT)&0x8000)pad|=XINPUT_GAMEPAD_DPAD_LEFT;
        if((GetAsyncKeyState('H')|GetAsyncKeyState(VK_RIGHT))&0x8000)pad|=XINPUT_GAMEPAD_DPAD_RIGHT;
        if(GetAsyncKeyState('I')&0x8000)pad|=XINPUT_GAMEPAD_X;
        if(now-launch<180)return Action::none;
        const auto act=keys.read(pad,now);
        if(act==Action::close && !nav.menu){last_back=now;close("back");}
        return act;
    }
    void present(View v,uint64_t now){
        if(!opened || paused_since)return;
        if(now<note_end)v.note=message;
        view=std::move(v);updated.store(now);refresh=now+125;
    }
};
} // namespace vicephone
