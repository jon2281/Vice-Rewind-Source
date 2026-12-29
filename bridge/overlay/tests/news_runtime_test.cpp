// Drive the production scheduler using only deterministic station telemetry.
// No game, player, song files, news recordings, network or audio required.
#include "vice_breaks.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <random>
#include <string>
#include <type_traits>
namespace {
struct Radio {
    unsigned id=100;
    float length=180,remaining=60;
    bool allow=true,native=false,accepted=true,songs=true,audible=true;
    unsigned skips=0,begins=0,ends=0;
    std::uint64_t time=3000;
} radio;
std::uint64_t GetTickCount64(){return radio.time;}
std::string messages;
template<class... A> void logf(const char* fmt,A... args){
    char buf[600]{};
    const int n=std::snprintf(buf,sizeof buf,fmt,args...);
    assert(n>0 && n<int(sizeof buf));
    messages+=buf;
    messages+='\n';
}
bool logged(const char* needle){return messages.find(needle)!=std::string::npos;}
namespace fm {
constexpr uint32_t kCustomHash=1;
struct NowPlaying{double len_s=180,pos_s=179.2;};
struct RadioEngine {
    unsigned seq=1,next=0;
    NowPlaying song{};
    unsigned now_playing_seq(){return seq;}
    NowPlaying now_playing(){return song;}
    int station_index() const {return 5;}
    void next_track(){++next;}
};
namespace dj {struct{bool busy()const{return false;}}host;}
bool game_audio_custom_heard(int,int){return radio.audible;}
bool real_station_break_begin(int){
    if(!radio.allow)return false;
    assert(!radio.native);radio.native=true;++radio.begins;return true;
}
void real_station_break_end(){assert(radio.native);radio.native=false;++radio.ends;}
}
struct {bool reaction=false;} dj_schedule;
namespace N::AUDIO {
enum Code {_SET_RADIO_STATION_MUSIC_ONLY,GET_CURRENT_TRACK_SOUND_NAME,_GET_CURRENT_TRACK_DURATION,
            _GET_CURRENT_TRACK_TIME_REMAINING,_SKIP_RADIO_STATION_FORWARD};
}
namespace vise::game {
struct NativeInvoker {
    template<class T,class... Args> T call(N::AUDIO::Code what,unsigned,Args... args)const{
        using namespace N::AUDIO;
        if constexpr(std::is_void_v<T>){
            assert(what==_SET_RADIO_STATION_MUSIC_ONLY);
            radio.songs=(... && bool(args));
        }else if constexpr(std::is_same_v<T,bool>){
            assert(what==_SKIP_RADIO_STATION_FORWARD);++radio.skips;return radio.accepted;
        }else if constexpr(std::is_same_v<T,float>){
            return what==_GET_CURRENT_TRACK_DURATION?radio.length:radio.remaining;
        }else return radio.id;
    }
};
}
struct {int ad_breaks=0;bool dj_enabled=true;int dj_news_minutes=1;}g_cfg;
struct Extra {std::string name="Custom 2";unsigned hash=2;};
Extra g_extras[1];
constexpr unsigned kKnownItems[]={201,203};
fm::RadioEngine g_engine;
fm::RadioEngine& cur_engine(){return g_engine;}
bool tune=true;
bool our_live(){return tune;}
int g_cur_x=-1,g_break_station=-1;
double g_break_quiet=0.;
bool g_game_paused=false,g_game_sound=true,g_user_paused=false,g_ad_hold=false;
enum class BreakState {idle,searching,on_air,back};
BreakState g_break=BreakState::idle;
viceair::BreakPolicy vice_break;
#include "../src/vice_break_runtime.inc"
void tick(bool editing=false,int ms=20){
    radio.time+=ms;
    ad_break_tick(vise::game::NativeInvoker{},ms/1000.,editing);
}
void ready(){
    radio.length=180;radio.id=100;radio.audible=true;radio.accepted=true;
    for(int i=0;i<230 && g_break==BreakState::back;++i)tick();
    assert(g_break==BreakState::idle && !radio.native && radio.songs && !g_ad_hold && !g_break_quiet);
    assert(radio.ends==radio.begins);
    ++g_engine.seq;
}
void queue(){vice_break.request(0,5,g_engine.seq);}
void start(){
    queue();tick();
    assert(g_break==BreakState::searching && radio.native && g_ad_hold && g_break_quiet>0.);
}
}
int main(){
    // At the observed manual change, no silence or table change can begin.
    queue();vice_break.transport(radio.time);tick();
    assert(!radio.begins && !g_ad_hold && !g_break_quiet);
    queue();tick();assert(!radio.begins);
    radio.time+=9000;
    queue();tick(true);assert(!radio.begins);
    queue();++g_engine.seq;tick();assert(!radio.begins);
    assert(logged("request cancelled before search (controls active)") && logged("request expired before search"));
    messages.clear();
    // No item in 14 requests. Include the late return of a rejected stinger.
    start();
    for(int i=0;i<110 && g_break==BreakState::searching;++i)tick();
    assert(g_break==BreakState::back && radio.skips==14 && !g_ad_hold);
    assert(!g_engine.next && !vice_break.news && vice_break.window.misses==1);
    assert(!vice_break.scan.changed && vice_break.scan.requests==14);
    radio.audible=false;radio.length=15;
    for(int n=0;n<18;++n){tick();assert(g_break_quiet>0.);}
    ready();assert(!dj_schedule.reaction);
    assert(logged("break: no match") && logged("(mixer confirmed)") && !logged("news candidate"));
    messages.clear();
    const auto before=radio.begins;
    queue();tick();assert(radio.begins==before);
    radio.time+=61000;
    // Reject an ad, ignore stale duration, then accept the eligible candidate.
    start();radio.id=201;radio.length=66;tick();
    assert(vice_break.scan.filtered==1 && g_break==BreakState::searching);
    radio.id=222;radio.length=0;tick();assert(g_break==BreakState::searching);
    radio.length=75;tick();
    assert(g_break==BreakState::on_air && g_ad_hold && !radio.native && radio.songs && !g_break_quiet);
    assert(!vice_break.window.misses && vice_break.news);
    for(int i=0;i<150;++i)tick();
    radio.id=230;tick();ready();assert(!g_engine.next && dj_schedule.reaction);
    assert(logged("break: timed news") && logged("news candidate") && logged("break: over after"));
    assert(logged("(mixer confirmed)") && !logged("handoff ended"));
    messages.clear();
    // A repeated id is not another bulletin. An interrupted candidate must
    // not trigger a false news reaction or a skip.
    start();radio.id=222;radio.length=72;tick();assert(g_break==BreakState::searching);
    radio.id=224;tick();assert(g_break==BreakState::on_air);
    radio.id=226;tick();ready();assert(!g_engine.next && !dj_schedule.reaction);
    radio.time+=61000;
    assert(logged("candidate lost") && !logged("break: over after"));
    messages.clear();
    // A real source change or manual action cancels a search.
    start();++g_engine.seq;tick();ready();
    start();vice_break.transport(radio.time);tick();ready();
    assert(!g_engine.next && !dj_schedule.reaction);
    radio.time+=9000;
    start();g_user_paused=true;tick();ready();assert(g_user_paused);g_user_paused=false;
    start();tune=false;tick();ready();tune=true;
    assert(logged("search cancelled") && logged("(left station)"));
    messages.clear();
    // Missing native clocks and rejected advances are reported separately.
    start();radio.remaining=0;tick();assert(vice_break.scan.noClock==1);
    radio.remaining=20;radio.accepted=false;
    for(int i=0;i<110 && g_break==BreakState::searching;++i)tick();
    assert(vice_break.scan.refused>0 && vice_break.scan.requests<=14);
    assert(!g_ad_hold && !g_engine.next);
    // Even a missing mixer receipt must not leave the car muted.
    radio.audible=false;
    for(int i=0;i<52;++i)tick();
    assert(!g_break_quiet);
    radio.length=180;
    for(int i=0;i<200 && g_break==BreakState::back;++i)tick();
    assert(g_break==BreakState::idle && !g_break_quiet && !g_ad_hold && !g_engine.next);
    assert(logged("(mixer unconfirmed)") && !logged("back to your music"));
    ready();
    // Random breaks without a match also resume without advancing, while a
    // genuine completed ad advances exactly once.
    g_cfg.ad_breaks=100;
    tick();assert(g_break==BreakState::searching);
    for(int i=0;i<110 && g_break==BreakState::searching;++i)tick();
    ready();assert(!g_engine.next);
    tick();radio.id=203;radio.length=57;tick();assert(g_break==BreakState::on_air);
    for(int i=0;i<70;++i)tick();
    radio.id=232;tick();ready();assert(g_engine.next==1);
    std::puts("PASS unforced tail, 14 misses, failed skip, late metadata, brief candidate, same-track recovery, cleanup, normal ad");
}