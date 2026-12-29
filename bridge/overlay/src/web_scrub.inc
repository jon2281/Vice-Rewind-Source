// Wheel controls, independent of rewind. The queue is stamped when the
// button is pressed so a delayed LT cannot scrub the next song or player.
struct ScrubTicket {
    unsigned source=0,song=0;
    uint64_t at=0;
    radio_web::Binding owner{};
} scrubTicket; // g_mu
int takeScrub(unsigned activation,unsigned song,bool web){
    if(!g_seek_ms.load())return 0;
    std::lock_guard lk(g_mu);
    const auto ms=g_seek_ms.exchange(0);
    if(!ms || g_in_helper)return ms;
    const auto q=scrubTicket;
    scrubTicket={};
    if(!web && !q.owner.pid)return ms;
    const auto now=GetTickCount64();
    if(!web || !q.owner.pid || !q.song || q.source!=activation || q.song!=song ||
       now<q.at || now-q.at>1050 || !radio_web::same_binding(q.owner,radio_web::bound.load())){
        L("vice-wheel: dropped seek on player or song change");return 0;
    }
    return ms;
}
struct WebScrub {
    using Tick=TenetPlayer::SourceTime;
    using State=GlobalSystemMediaTransportControlsSessionPlaybackStatus;
    vice_transport::Seek request;
    Tick dispatched{};
    uint64_t lastLog=0;
    void reset(){request={};dispatched={};}
    void note(const char* s){
        const auto now=GetTickCount64();
        if(!lastLog || now>=lastLog+1000){lastLog=now;L("vice-wheel: YouTube Music seek %s",s);}
    }
    void report(unsigned id,uint64_t now,bool playing,double at,double length,Tick updated,Tick observed){
        using R=vice_transport::Seek::Receipt;
        if(!request.awaiting)return;
        const auto target=request.last;
        const auto status=request.poll(id,now,updated>=dispatched && updated<=observed,playing,at,length);
        if(status==R::confirmed){
            if(!lastLog || now>=lastLog+900){
                lastLog=now;
                L("vice-wheel: YouTube Music seek confirmed (target %.2f s, observed %.2f s)",target,at);
            }
        }else if(status==R::expired)note("unconfirmed, no automatic retry");
        else if(status==R::changed)note("ended on track change or pause");
    }
    void issue(const GlobalSystemMediaTransportControlsSession& session,unsigned activation,unsigned song,
               const std::wstring& track,int ms){
        try{
            if(track.empty() || track==L"\n" || !radio_web::enabled() || !radio_web::prefer.load() ||
               g_quit || g_tenet_waiting.load() || !g_playback.load().playing){
                reset();note("not active");return;
            }
            const auto binding=radio_web::bound.load();
            const auto op=session.TryGetMediaPropertiesAsync();
            const auto props=op?op.get():nullptr;
            const auto info=session.GetPlaybackInfo();
            const auto timeline=session.GetTimelineProperties();
            if(!props || !info || !timeline ||
               std::wstring(props.Title())+L"\n"+std::wstring(props.Artist())!=track){
                reset();note("skipped after song changed");return;
            }
            const auto controls=info.Controls();
            const auto rate=info.PlaybackRate();
            const bool playing=info.PlaybackStatus()==State::Playing;
            const auto updated=timeline.LastUpdatedTime();
            const auto observed=winrt::clock::now();
            if(!controls || !controls.IsPlaybackPositionEnabled() || (rate && std::abs(rate.Value()-1.)>.01) ||
               (!playing && ms!=-86400000) || (playing && (updated<=Tick{} || updated>observed))){
                reset();note("unavailable in player");return;
            }
            const auto seconds=[](auto t){return std::chrono::duration<double>(t).count();};
            const auto start=timeline.StartTime();
            const auto length=seconds(timeline.EndTime()-start);
            const auto position=seconds(timeline.Position()-start)+(playing?seconds(observed-updated):0.);
            const auto low=seconds(timeline.MinSeekTime()-start);
            const auto high=seconds(timeline.MaxSeekTime()-start);
            const auto now=GetTickCount64();
            const auto dest=request.plan(song,now,position,length,low,high,ms);
            if(dest<0 || g_quit || g_selection.current()!=activation || !g_playback.load().playing ||
               g_tenet_waiting.load() || !radio_web::same_binding(binding,radio_web::bound.load()) ||
               !radio_web::valid(binding) || !radio_web::prefer.load()){
                reset();note("cancelled on playback change");return;
            }
            const auto absolute=start+std::chrono::milliseconds(static_cast<int64_t>(std::llround(dest*1000.)));
            dispatched=winrt::clock::now();
            const auto action=session.TryChangePlaybackPositionAsync(absolute.count());
            if(!action || !action.get()){reset();note("declined by player");return;}
            request.accepted(song,now,dest,length);
        }catch(...){reset();note("unavailable, no retry");}
    }
};
