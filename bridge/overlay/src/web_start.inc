// Included inside the media controller. Its existing Windows MTA and mixer
// own the whole handoff. No extra resident service, no game-thread COM.
struct WebStarter {
    using Session=GlobalSystemMediaTransportControlsSession;
    using Manager=GlobalSystemMediaTransportControlsSessionManager;
    using Status=GlobalSystemMediaTransportControlsSessionPlaybackStatus;
    using State=vice_transport::Player;
    using Result=radio_web::Outcome;
    uint64_t id=0;
    vice_transport::Activation flow;
    Session commanded{nullptr};
    radio_web::Binding owner{};
    bool confirmed=false;
    // A second MusicProfile session makes even a seemingly exact match unsafe.
    static State lookup(const Manager& mgr,Session& current){
        current=nullptr;
        const auto sessions=mgr.GetSessions();
        if(!sessions)return State::pending;
        for(const auto& s:sessions){
            if(!s)return State::pending;
            const std::wstring name{s.SourceAppUserModelId()};
            if(radio_web::session(name)){
                if(current)return State::ambiguous;
                current=s;
            }else if(lower(name).find(L".musicprofile.")!=std::wstring::npos)return State::ambiguous;
        }
        if(!current)return State::absent;
        const auto info=current.GetPlaybackInfo();
        if(!info)return State::pending;
        if(info.PlaybackStatus()==Status::Playing)return State::playing;
        if(info.PlaybackStatus()==Status::Paused || info.PlaybackStatus()==Status::Stopped)
            return State::paused;
        return State::pending;
    }
    bool eligible() const {
        return !g_quit && !g_in_helper && radio_web::launch.waiting(id,GetTickCount64()) &&
               radio_web::same_binding(owner,radio_web::from_shortcut());
    }
    void clear(bool accepted,const Manager& mgr){
        // Only undo a Play we sent to that exact session if the phone left
        // mid-switch. Never pause something that was already playing.
        if(!accepted && flow.issued && commanded && radio_web::same_binding(owner,radio_web::from_shortcut())){
            try{
                Session s{nullptr};
                if(lookup(mgr,s)==State::playing && s==commanded){
                    auto op=s.TryPauseAsync();
                    if(op)op.get();
                }
            }catch(...){}
        }
        commanded=nullptr;confirmed=false;id=0;flow={};owner={};
    }
    void poll(const Manager& mgr,MixerSessions& mixer,ULONGLONG& fast){
        auto& box=radio_web::launch;
        if(!id && !box.active())return;
        const auto q=box.snapshot();
        const auto now=GetTickCount64();
        if(id && q.serial!=id)clear(confirmed && q.status==Result::ready,mgr);
        if(!q.serial)return;
        if(q.status!=Result::starting || !q.valid(now)){
            if(id && (!q.valid(now) || q.status!=Result::ready))clear(false,mgr);
            return;
        }
        if(!id){id=q.serial;owner=q.owner;flow={q.start,false};}
        auto finish=[&](Result r){
            const bool posted=box.answer(id,r,GetTickCount64());
            if(posted && r==Result::ready){
                confirmed=true;
                L("vice-web: YouTube Music playback confirmed (%s)",flow.issued?"resumed":"already playing");
            }else{
                if(posted)L("vice-web: resume stopped (%d), keeping previous player",int(r));
                clear(false,mgr);
            }
        };
        try{
            if(!eligible()){finish(Result::missing);return;}
            Session player{nullptr};
            const auto state=lookup(mgr,player);
            if(state==State::ambiguous || (commanded && player && player!=commanded)){
                finish(Result::ambiguous);return;
            }
            if(flow.issued && player && !commanded)commanded=player;
            auto quiet=[&]{
                SpotifyMixerCheck level;
                set_mixer_volume(mixer,{L"chrome.exe"},kSpotifyQuietVolume,false,&level,true,false,owner);
                fast=GetTickCount64()+500;
                // A cold browser may have no audio stream until the first Play.
                // Keep the normal fast mixer scan for that case.
                return !level.failed;
            };
            // Refresh only our temporary, player-specific lease until the normal
            // in-game route takes over. Do not lower an existing playing source.
            if(flow.issued && !quiet()){finish(Result::declined);return;}
            const auto step=flow.poll(state,now);
            using Step=vice_transport::Step;
            if(step==Step::confirm){finish(Result::ready);return;}
            if(step==Step::wait)return;
            if(step==Step::timeout){finish(Result::timeout);return;}
            if(step==Step::play){
                auto info=player.GetPlaybackInfo();
                auto controls=info?info.Controls():nullptr;
                if(!controls || !controls.IsPlayEnabled()){finish(Result::declined);return;}
                if(!eligible() || !quiet() || !eligible()){finish(Result::declined);return;}
                auto op=player.TryPlayAsync();
                if(!op || !op.get()){finish(Result::declined);return;}
                flow.issued=true;commanded=player;
                L("vice-web: requested Play on dedicated Windows session");
                return;
            }
            if(step==Step::control){
                // This predicate is called before the search and once more at
                // dispatch. A late session always wins over a browser action.
                auto check=[&]{
                    Session current{nullptr};
                    return eligible() && lookup(mgr,current)==State::absent && quiet() && eligible();
                };
                const auto c=radio_web::startLoadedPlayer(owner,check);
                if(c==radio_web::Click::changed)return;
                if(c!=radio_web::Click::sent){
                    finish(c==radio_web::Click::ambiguous?Result::ambiguous:Result::missing);return;
                }
                flow.issued=true;fast=GetTickCount64()+500;
                L("vice-web: requested Play on loaded RadioWeb player bar");
            }
        }catch(...){finish(Result::declined);}
    }
};
