// Generate real home-screen callbacks, keyboard/pad edges and media changes
// around the production script handler. No windows, live player or account.
#include <windows.h>
#include <xinput.h>
#include <cassert>
#include <algorithm>
#include "vice_bubble_home.hpp"
#include "spotify.hpp"
#include "vice_wheel_art.hpp"
#include "vice_home_strip.hpp"
#include <tuple>
#include <optional>
#include <iostream>
namespace vicehome{
Report current{Layout::pending,0};
bool dock=false;
bool start(bool)noexcept{return true;}
bool selectable()noexcept{return dock && ready();}
void stop()noexcept{current.result=Layout::disabled;}
Report report()noexcept{return current;}
}
namespace vicephone{enum class Action {play=1,next,previous};}
namespace {
struct Sim {
    vise_gameui_phone_state_v1 state{};
    vise_gameui_phone_call_info_t call{};
    vise_gameui_phone_grid_v1 grid{};
    int open=1;
    int uploads=0,releases=0;
    bool busy=false,transparent=false,sony=false; 
    bool web=false,found=true,focus=true,rewinding=false;
    uint64_t now=2000;
    int key=0,code=0,commands=0,reads=0;
    int watched=0;
    bool lastPlaying=false;
    uint32_t pulses[3]{};
    fm::SpotifyState media{};
    Sim(){
        media.target=1;media.playing=media.found=true;media.pos_s=50;media.len_s=200;
        media.title="A long title / with spaces";media.artist="Artist";media.tenet_session=5;media.song_id=76;
        state.home_active=1;state.home_fill_generation=3;
        grid.inputs_enabled=grid.count=1;grid.tiles[0].enabled=1;
    }
} sim;
struct { vise_gameui_api_v1 api{}; unsigned tile=1; bool opened=false; uint64_t pending_until=0; } phone_ui;
#include "handset_sim.inc"
struct { bool loaded=true,bubble=true,sunset=true,transport=true;void load(int){} } phone_theme;
struct {bool spotify=true,cover_art=true;} g_cfg;
struct {bool keyboard=false;} g_last_input;
struct {bool syncing()const{return sim.rewinding;}} g_tenet;
int g_dir=0,g_spotify_station=0,g_cur_x=-1;
WORD g_pad_now=0;
uint64_t phone_changing_until=0;
bool g_custom_here=true,g_user_paused=false,g_active=true;
bool vice_phone_source(){return sim.found;}
bool vice_web_player(){return sim.web;}
bool vice_extra_player(){return false;}
bool our_live(){return true;}
bool xbox_names(){return !sim.sony;}
void logf(const char*,...){}
struct {
    std::shared_ptr<const fm::CoverImage> image;
    int queries=0;
    std::shared_ptr<const fm::CoverImage> tick(const std::string& key,int,const auto& bytes,const char*){
        assert(bytes && bytes==sim.media.art);
        assert(key=="m:"+sim.media.title+'\x1f'+sim.media.artist+'\x1f'+std::to_string(reinterpret_cast<size_t>(bytes.get())));
        ++queries;return image;
    }
} g_cover;
void phone_transport(vicephone::Action a,bool,uint64_t,bool,bool playing){sim.code=int(a);++sim.commands;sim.lastPlaying=playing;}
}
namespace fm{
SpotifyState spotify_state(){return sim.media;}
namespace radio_web{bool enabled(){return sim.web;}}
}
namespace {
#define GetAsyncKeyState(keyCode) ((keyCode)==sim.key?0x8000:0)
#include "vice_bubble.inc"
#undef GetAsyncKeyState
void setup(){
    auto& a=phone_ui.api;
    a.ctx=&sim;a.size=sizeof a;
    a.phone_is_open=[](void*,int32_t* v){*v=sim.open;return VISE_OK;};
    a.phone_call_state=[](void*,vise_gameui_phone_call_info_t* v){*v=sim.call;return VISE_OK;};
    a.phone_screen_state=[](void*,vise_gameui_phone_state_v1* v){*v=sim.state;return VISE_OK;};
    a.phone_grid_snapshot=[](void*,vise_gameui_phone_grid_v1* v){*v=sim.grid;++sim.reads;return VISE_OK;};
    a.picture_rgba=[](void*,const char* id,unsigned w,unsigned h,const uint8_t* data,size_t n,uint64_t* key){
        assert(w==::vicephone::stripWidth && h==::vicephone::stripHeight && n==w*h*4 && data);
        assert(std::string(id)==vicehome::artName);
        if(sim.busy)return VISE_ERR_UNAVAILABLE;
        sim.transparent=std::all_of(data,data+n,[](auto p){return p==0;});
        ++sim.uploads;*key=901ull;return VISE_OK;
    };
    a.picture_release=[](void*,uint64_t key){assert(key==901);++sim.releases;return VISE_OK;};
    // The notification label, wallpaper, overlays and desktop are all unavailable.
}
using namespace vicebubble;
bool frame(int key=0,WORD pad=0,int dt=20){
    sim.now+=dt;g_pad_now=pad;sim.key=key;
    sim.media.player_web=sim.web;sim.media.metadata_ms=sim.now;
    music_bubble.pollRow(sim.focus,sim.now);
    music_bubble.tick(sim.focus,true,sim.now);
    return music_bubble.controls(sim.now);
}
void idle(int n=16){while(n--)frame();}
constexpr WORD rs=XINPUT_GAMEPAD_RIGHT_THUMB;
void check_blocked(auto& field,auto value){
    auto old=field;
    idle();assert(frame());
    frame(0,rs);field=value;
    assert(!frame(0,0,110));field=old;
    frame('K',0,280);frame('K');idle(2);
    assert(sim.commands==0);
}
static void art_test(){
    using namespace fm;
    vise_gameui_api_v1 a{};a.size=sizeof a;a.ctx=&sim;
    int uploads=0,releases=0;
    struct Stats{int* uploads;int* releases;bool err=false;};
    Stats calls{&uploads,&releases};a.ctx=&calls;
    a.picture_release=[](void* ctx,uint64_t key){assert(key==901);++*static_cast<Stats*>(ctx)->releases;return VISE_OK;};
    a.picture_rgba=[](void* ctx,const char* id,unsigned w,unsigned h,const uint8_t* data,size_t n,uint64_t* key){
        auto s=static_cast<Stats*>(ctx);
        ++*s->uploads;
        if(s->err)return VISE_ERR_UNAVAILABLE;
        assert(std::string(id)=="vice_air_custom_now_01" && w==2 && h==2 && n==16);
        assert(data[0]==4 && data[8]==20);
        *key=901;return VISE_OK;
    };
    WheelCover wheel;
    auto cover=std::make_shared<CoverImage>();
    cover->w=4;cover->h=2;
    assert(!wheel.prepare(a,cover));
    for(int i=0;i<32;++i)cover->rgba.push_back(uint8_t(i));
    for(int i=0;i<150;++i)assert(wheel.prepare(a,cover)==901);
    assert(uploads==1 && !wheel.prepare(a,{}));
    calls.err=true;
    auto next=std::make_shared<CoverImage>(*cover);
    for(int i=0;i<30;++i)assert(!wheel.prepare(a,next));
    assert(uploads==5);
    calls.err=false;
    assert(wheel.prepare(a,std::make_shared<CoverImage>(*next))==901);
    assert(uploads==6);
    a.size=12;assert(!wheel.prepare(a,cover));
    wheel.release(a);assert(releases==1 && !wheel.key);
    ArtWindow poll;
    assert(poll.due(0,true,true));poll.sampled(0,false);
    assert(!poll.due(649,false,true) && !poll.due(650,false,false));
    assert(poll.due(700,false,true));poll.sampled(700,true);
    assert(!poll.due(10000,false,true));
    assert(poll.due(10001,true,true));
    for(int i=0;i<5;i++)poll.sampled(i*8000,false);
    assert(!poll.due(999999,false,true));
    // Captured RadioWeb sequence. Empty, interim art, final art.
    assert(poll.due(1000000,true,true));
    poll.sampled(1000000,false,true);
    assert(poll.due(1000650,false,true));poll.sampled(1000650,true,true);
    assert(!poll.due(1002199,false,true) && poll.due(1002200,false,true));
    poll.sampled(1002200,true,true);
    assert(!poll.due(1009999,false,true));
}
}
int main(){
    setup();art_test();
    assert(music_bubble.suppressCard(100,101,4,false)); // phone open
    assert(!music_bubble.suppressCard(100,101,4,true)); // real wheel retains its own panel
    sim.open=0;
    assert(music_bubble.suppressCard(100,404,4,false)); // no stray card on close
    assert(!music_bubble.suppressCard(420,425,4,false));
    phone_ui.opened=true;
    assert(music_bubble.suppressCard(420,426,4,false));
    phone_ui.opened=false;sim.open=1;
    sim.media.metadata_ms=5;
    assert(!sim.media.current(true,6) && !sim.media.current(false,3000) && sim.media.current(false,7));
    sim.open=0;idle(50);
    assert(!frame() && sim.uploads==2 && phone_glass.worker.requests==1);
    assert(!sim.transparent && phone_glass.worker.page.title==sim.media.title);
    sim.open=1;idle();assert(!frame()); // still no native layout, no ghost keys
    frame('L');idle();assert(!sim.commands);
    vicehome::current={vicehome::Layout::installed,1};idle();
    assert(frame() && sim.uploads==2);
    sim.grid.tiles[0].notification_visible=1;idle();
    assert(music_bubble.home.notification && sim.uploads==2);
    sim.grid.tiles[0].notification_visible=0;idle();
    assert(!music_bubble.home.notification && sim.uploads==2);
    sim.media.title="Short";idle();
    assert(phone_glass.worker.page.title=="Short" && sim.uploads==3);
    idle(160);assert(sim.uploads==3);
    sim.sony=true;idle();assert(phone_glass.worker.page.note=="R3");
    g_last_input.keyboard=true;idle();assert(phone_glass.worker.page.note=="K");
    sim.sony=false;g_last_input.keyboard=false;idle();
    assert(phone_glass.worker.page.note=="RS");
    assert(clean("  Hello~n~ <Bob>\\",12).find('~')==std::string::npos);
    assert(clean("abc\n\tdef",7)=="abc def");
    assert(clean("Björk",5)=="Björk" && clean("🌴🌴",1)=="🌴…");
    assert(clean("\xf0\x90",1).empty());
    check_blocked(phone_glass.session,true);check_blocked(phone_glass.surface.id,11);
    check_blocked(sim.open,0);check_blocked(sim.focus,false);check_blocked(sim.grid.inputs_enabled,0);
    check_blocked(sim.grid.focused_index,-1);check_blocked(sim.grid.focused_index,2);check_blocked(sim.grid.count,65);
    check_blocked(sim.grid.tiles[0].enabled,0);
    check_blocked(sim.call.state,VISE_GAMEUI_PHONE_CALL_RINGING);check_blocked(sim.call.is_on_call,1);
    check_blocked(sim.call.state,VISE_GAMEUI_PHONE_CALL_CONNECTED);
    check_blocked(sim.state.home_active,0);check_blocked(sim.state.home_fill_active,1);
    check_blocked(sim.state.native_overlay_busy,1);check_blocked(sim.state.overlay_token,75);
    check_blocked(phone_ui.opened,true);check_blocked(phone_glass.surface.closing,true);
    check_blocked(phone_ui.pending_until,1);check_blocked(phone_theme.bubble,false);
    check_blocked(sim.rewinding,true);check_blocked(sim.media.target,3);check_blocked(sim.media.found,false);
    check_blocked(sim.media.title,std::string());check_blocked(g_cfg.spotify,false);
    check_blocked(phone_ui.api.size,10);
    idle();frame(0,rs);++sim.media.song_id;frame();idle();
    frame(0,rs);sim.web=true;frame();idle();
    assert(frame() && music_bubble.previous.web);
    frame(0,rs);++sim.media.tenet_session;frame();idle();
    frame(0,rs);++sim.state.home_fill_generation;frame();idle();
    frame(0,rs);frame(0,rs|XINPUT_GAMEPAD_RIGHT_SHOULDER);idle();
    frame(0,rs);frame(0,0,310);idle();
    assert(!sim.commands);

    frame(0,rs);frame();
    assert(sim.commands==1 && sim.code==1);
    idle();for(int i=0;i<80;++i)frame(0,rs);idle();
    assert(sim.commands==2 && sim.code==2);
    for(auto [key,want]:{std::pair{'J',3},{'K',1},{'L',2}}){
        int count=sim.commands;
        for(int i=0;i<30;++i)frame(key);
        assert(sim.commands==count+1 && sim.code==want);
        idle();
    }
    g_user_paused=true;idle();assert(!frame() && sim.transparent);
    g_user_paused=false;sim.media.playing=false;idle();assert(!frame() && sim.transparent);
    sim.media.playing=true;idle();assert(frame());
    sim.open=0;idle();int last=sim.uploads;
    sim.media.title="Unavailable";sim.busy=true;
    sim.open=1;++sim.state.home_fill_generation;idle();assert(!frame());
    int count=sim.commands;frame('L');assert(sim.commands==count && last==sim.uploads);
    sim.busy=false;idle();assert(frame());
    sim.media.title="Changing";phone_glass.worker.wait=true;idle();
    assert(!frame() && phone_glass.worker.queued);
    phone_ui.opened=true;idle();assert(!phone_glass.worker.queued && !frame());
    phone_ui.opened=false;phone_glass.worker.wait=false;phone_glass.worker.wrongSize=true;
    sim.media.title="New";idle();assert(!frame());
    phone_glass.worker.wrongSize=false;idle(54);assert(frame());
    int reads=sim.reads;
    for(int i=0;i<120;++i)frame(0,0,8);
    assert(sim.reads-reads<=11);
    int uploads=sim.uploads;
    for(int i=0;i<200;++i){sim.media.title=std::to_string(i);frame(0,0,10);}
    assert(sim.uploads-uploads<=8);
    idle(70);assert(frame() && phone_glass.worker.page.title=="199");
    // The three native Select pulses work without an icon highlighted.
    auto& api=music_bubble.events.api;
    api.ctx=&sim;
    api.watch=[](void*,uint32_t id,int32_t on){
        auto& ids=vicehome::TransportEvents::ids;
        const auto i=std::find(ids.begin(),ids.end(),id)-ids.begin();
        assert(i>=0 && i<3);sim.watched+=on?1:-1;
        if(!on)sim.pulses[i]=0;
        return VISE_OK;
    };
    api.poll=[](void*,uint32_t id,uint32_t* out){
        auto& ids=vicehome::TransportEvents::ids;
        const auto i=std::find(ids.begin(),ids.end(),id)-ids.begin();
        assert(i>=0 && i<3 && sim.watched==3);
        *out=sim.pulses[i];sim.pulses[i]=0;return VISE_OK;
    };
    vicehome::dock=true;sim.grid.focused_index=-1;idle(30);
    assert(sim.watched==3 && frame() && phone_glass.worker.page.note=="buttons");
    for(int index=0;index<3;++index){
        const int codes[]={3,1,2};int prev=sim.commands;
        sim.pulses[index]=3;frame(0,XINPUT_GAMEPAD_A);
        assert(sim.commands==prev+1 && sim.code==codes[index]);
        sim.pulses[index]=1;frame(0,XINPUT_GAMEPAD_A);idle();
        assert(sim.commands==prev+1);
    }
    // Different artwork can arrive well after the title. A repaint does
    // not steal a button or requeue the old album on a player switch.
    auto sleeve=[](uint8_t color){
        auto art=std::make_shared<fm::CoverImage>();
        art->w=art->h=64;art->rgba.assign(64*64*4,color);return art;
    };
    auto first=sleeve(24),second=sleeve(130),third=sleeve(234);
    auto bytes=[](uint8_t a){return std::make_shared<const std::vector<uint8_t>>(12,a);};
    auto& page=phone_glass.worker.page;
    const auto sameTitle=sim.media.title;
    sim.media.art=bytes(1);g_cover.image.reset();idle(20);
    assert(!page.cover && frame());
    g_cover.image=first;idle(30);assert(page.cover==first && frame());
    auto requests=g_cover.queries,firstUploads=sim.uploads;idle(140);
    assert(g_cover.queries==requests && sim.uploads==firstUploads);
    sim.media.art=bytes(2);g_cover.image=second;phone_glass.worker.wait=true;
    idle(20);assert(page.cover==second && phone_glass.worker.queued && frame());
    count=sim.commands;sim.pulses[2]=1;frame(0,XINPUT_GAMEPAD_A);
    assert(sim.code==2 && sim.commands==count+1);
    // A newer cover arrives before the previous paint completed.
    sim.media.art=bytes(3);g_cover.image=third;idle(20);
    assert(phone_glass.worker.queued && page.cover==third);
    phone_glass.worker.wait=false;idle(30);
    assert(music_bubble.strip.prepared && music_bubble.strip.art==third);
    assert(sim.uploads==firstUploads+1);
    g_cfg.cover_art=false;idle(25);assert(!page.cover && !music_bubble.strip.art);
    g_cfg.cover_art=true;idle(25);assert(page.cover==third);
    // Same title with missing cover after handoff. Never reuse the first player's sleeve.
    sim.web=!sim.web;sim.media.art.reset();++sim.media.tenet_session;idle(25);
    assert(!page.cover && page.title==sameTitle && !music_bubble.strip.art);
    sim.media.art=bytes(4);g_cover.image=first;idle(25);assert(page.cover==first);
    ++sim.media.song_id;sim.media.art=bytes(5);g_cover.image.reset();idle(22);
    assert(!page.cover && frame()); // no decode forever still leaves controls live
    sim.media.art.reset();idle(20);
    g_user_paused=true;g_active=false;sim.media.playing=false;idle();
    assert(frame() && !sim.transparent);
    count=sim.commands;sim.pulses[1]=1;frame();
    assert(sim.commands==count+1 && sim.code==1 && !sim.lastPlaying);
    g_user_paused=false;g_active=true;sim.media.playing=true;idle();
    count=sim.commands;
    sim.pulses[2]=sim.pulses[1]=1;frame();idle();
    sim.pulses[1]=1;++sim.state.home_fill_generation;frame();idle();
    sim.pulses[1]=1;sim.call.is_on_call=1;frame();assert(sim.watched==0);
    sim.call.is_on_call=0;idle();assert(sim.watched==3);
    sim.pulses[0]=1;sim.state.native_overlay_busy=1;frame();assert(!sim.watched);
    sim.state.native_overlay_busy=0;idle();sim.media.found=false;idle();
    assert(!frame() && !sim.transparent && phone_glass.worker.page.note=="idle");
    sim.pulses[2]=1;frame();idle();
    sim.media.found=true;idle(30);
    assert(sim.commands==count);
    sim.grid.focused_index=0;idle();
    // A staggered LB+RB rewind chord never sends a previous or next command.
    frame(0,XINPUT_GAMEPAD_LEFT_SHOULDER);
    frame(0,XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER);
    frame(0,XINPUT_GAMEPAD_RIGHT_SHOULDER);idle();
    assert(sim.commands==count);
    for(int i=0;i<40;++i)frame(0,XINPUT_GAMEPAD_RIGHT_SHOULDER);
    idle();assert(sim.commands==count);
    frame(0,XINPUT_GAMEPAD_LEFT_SHOULDER);idle();
    assert(sim.code==3 && sim.commands==count+1);
    frame(0,XINPUT_GAMEPAD_RIGHT_SHOULDER);idle();
    assert(sim.code==2 && sim.commands==count+2);
    count=sim.commands;vicehome::dock=false;idle();
    assert(!sim.watched);
    // A different home layout deactivates playback controls immediately.
    idle();frame(0,rs);
    vicehome::current={vicehome::Layout::conflict,2};
    assert(!frame() && sim.transparent && sim.commands==count);
    last=sim.uploads;idle(60);assert(!frame() && sim.uploads==last);
    music_bubble.stop();assert(sim.releases==1);
    std::cout<<"PASS stock phone row, no ghost inputs, both players, pause, pads, calls, focus, burst skips and conflict shutdown.\n";
}
