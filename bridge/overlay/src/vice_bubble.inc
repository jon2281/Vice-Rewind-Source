// Home transport and the full app share the same player and one idle worker.
// Home input belongs to this frame only. No pop-up, HUD or wallpaper change.
struct MusicBubble {
    vicebubble::Home home;
    vicebubble::Home buttonHome;
    vicehome::TransportEvents events;
    vicebubble::Command row=vicebubble::Command::none;
    uint64_t blockAcceptUntil=0,nextFetch=0,nextButtonCheck=0,afterAction=0;
    bool listeners=false;
    vicebubble::Strip strip;
    vicebubble::Keys keys;
    vicebubble::Shoulders shoulders;
    vicebubble::Identity previous;
    std::string title;
    std::shared_ptr<const fm::CoverImage> art;
    std::weak_ptr<const std::vector<uint8_t>> encoded;
    uint64_t artDeadline=0;
    bool currentPicture=false;
    bool announcedFallback=false;
    uint64_t frameLogged=0;
    uint64_t lastTransport=0;
    void noteFrame(bool onHome){
        if(strip.frames.fallback && !announcedFallback){
            announcedFallback=true;
            logf("vice-home: private picture bind unavailable, using direct upload (status %d)",strip.frames.lastStatus);
        }
        if(strip.routed && strip.frames.serial!=frameLogged){
            frameLogged=strip.frames.serial;
            logf("vice-home: frame %llu bound, slot %d, %s, %s",
                static_cast<unsigned long long>(frameLogged),strip.frames.active+1,
                onHome?"Home open":"Home inactive",strip.art?"cover":"station mark");
        }
    }
    void forgetArt(){
        art.reset();encoded.reset();artDeadline=0;currentPicture=false;
    }
    void seekArt(const fm::SpotifyState& m,uint64_t now){
        if(!g_cfg.cover_art || !m.art || m.art->empty()){
            art.reset();encoded.reset();artDeadline=0;return;
        }
        if(encoded.lock()!=m.art){
            art.reset();encoded=m.art;artDeadline=now+175;
        }
        if(!art){
            // Same decoded request as the station and full player. The decoder
            // and screen painter run off the game thread. No network fetch.
            const auto key="m:"+m.title+'\x1f'+m.artist+'\x1f'+std::to_string(reinterpret_cast<size_t>(m.art.get()));
            art=g_cover.tick(key,{},m.art,"Vice Air home artwork");
            if(art)artDeadline=0;
        }
    }
    const char* hint="K";
    uint64_t refresh=0,shown=0,probe=0,problemAt=0,hiddenCard=0;
    bool live=false,observed=false,observedDot=false,started=false;
    unsigned layouts=0;
    uint64_t lastHomeCheck=0;
    bool missingReported=false;
    bool controls(uint64_t now)const{return live && vicebubble::fresh(now,shown);}
    bool pollRow(bool safe,uint64_t now){
        using Cmd=vicebubble::Command;
        row=Cmd::none;
        auto& a=phone_ui.api;
        const bool candidate=safe && vicehome::selectable() && phone_ui.tile && a.ctx && phone_theme.bubble &&
            !phone_ui.opened && !phone_ui.pending_until && !phone_glass.session && !phone_glass.surface.id &&
            !phone_glass.surface.attached && !phone_glass.surface.closing && now>=phone_glass.back_until &&
            now>=phone_changing_until && !g_tenet.syncing();
        if(!candidate || !buttonHome.read(a,!events.primed || now>=nextButtonCheck,true)){
            events.release();nextButtonCheck=0;blockAcceptUntil=0;return false;
        }
        if(now>=nextButtonCheck)nextButtonCheck=now+100;
        if(!events.api.ctx && now>=nextFetch){
            nextFetch=now+3000;
            const auto mod=GetModuleHandleW(L"vise_core.dll");
            const auto get=mod?reinterpret_cast<vicehome::Fetch>(GetProcAddress(mod,"vise_core_get_gameui_api")):nullptr;
            if(!events.api.fetch(get,a.ctx))logf("vice-home: Select API unavailable, using direct shortcuts");
        }
        row=events.sample(true,buttonHome.fill,buttonHome.clear,now);
        if(listeners!=bool(events.held)){
            listeners=bool(events.held);
            logf("vice-home: native button listeners %s",listeners?"ready":"unavailable");
        }
        if(row!=Cmd::none){
            blockAcceptUntil=now+140;
            logf("vice-home: native selection %s",row==Cmd::previous?"previous":row==Cmd::next?"next":"play-pause");
        }
        return now<blockAcceptUntil;
    }
    // Consume the ordinary timed HUD card while the handset is up. A skip
    // in the app must not generate a second, floating version of the title
    // or bring the same title back when the player puts the phone away.
    bool suppressCard(uint64_t card,uint64_t now,float lifetime,bool wheel){
        if(!card || wheel)return false; // keep the real wheel's card
        if(card==hiddenCard)return true;
        if(now>=card && now-card>uint64_t(std::clamp(lifetime,0.f,120.f)*1000)+500)return false;
        const auto& a=phone_ui.api;
        int32_t open=0;
        if(phone_ui.opened || phone_ui.pending_until || phone_glass.session ||
           (a.ctx && a.size>=offsetof(vise_gameui_api_v1,phone_is_open)+sizeof a.phone_is_open &&
            a.phone_is_open && a.phone_is_open(a.ctx,&open)==VISE_OK && open)){
            hiddenCard=card;return true;
        }
        return false;
    }
    void disarm(){keys={};shoulders={};live=false;shown=0;}
    void hide(uint64_t now){
        const bool before=strip.visible;
        strip.suspend(phone_ui.api,phone_glass.worker,now);forgetArt();
        if(before && !strip.visible)logf("vice-home: native picture cleared");
        disarm();observed=false;refresh=probe=0;
    }
    // Keep the dock useful as a resume target. During a handoff, leave the
    // already uploaded frame intact and give the painter to the full player.
    void waitForPlayer(uint64_t now,bool dock,bool idle){
        if(!dock){hide(now);return;}
        disarm();observed=false;refresh=0;
        if(!idle){if(strip.busy)strip.cancel(phone_glass.worker);return;}
        forgetArt();
        if(now<probe)return;
        try{
            const char* message=vice_phone_source()?"No song loaded":"Tune to Custom";
            auto r=strip.compose(phone_ui.api,phone_glass.worker,message,"idle",phone_theme.sunset,now);
            probe=now+(r==vicebubble::Strip::Result::waiting?25:160);
        }catch(...){probe=now+600;}
    }
    void stop(){
        events.release();forgetArt();
        vicehome::stop();disarm();
        strip.stop(phone_ui.api,phone_glass.worker);
    }
    unsigned buttons(uint64_t now){
        using namespace vicebubble;
        auto held=[](int k){return (GetAsyncKeyState(k)&0x8000)!=0;};
        constexpr auto raw=XINPUT_GAMEPAD_RIGHT_THUMB|XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if((g_pad_now & ~raw) || held(VK_MENU) || held(VK_CONTROL) ||
           held(VK_SHIFT) || held(VK_RETURN) || held(VK_ESCAPE) || held(VK_BACK) || held(VK_SPACE) ||
           held(VK_LWIN) || held(VK_RWIN) || held('R') || held(VK_OEM_3)){shoulders={};return blocked;}
        const auto lr=((g_pad_now&XINPUT_GAMEPAD_LEFT_SHOULDER)?back:0u) |
                      ((g_pad_now&XINPUT_GAMEPAD_RIGHT_SHOULDER)?forward:0u);
        const auto other=((g_pad_now&XINPUT_GAMEPAD_RIGHT_THUMB)?stick:0u) |
               (held('J')?back:0u) | (held('K')?toggle:0u) | (held('L')?forward:0u);
        return other|shoulders.sample(lr,other,now);
    }
    void tick(bool allowed,bool car,uint64_t now){
        using namespace vicebubble;
        using R=Strip::Result;
        auto& api=phone_ui.api;
        if(!phone_ui.tile || !api.ctx || api.size<offsetof(vise_gameui_api_v1,phone_screen_state)+sizeof api.phone_screen_state){
            hide(now);return;
        }
        phone_theme.load(g_dir);
        if(!phone_theme.bubble){hide(now);return;}
        if(!started){
            const auto core=GetModuleHandleW(L"vise_core.dll");
            const auto get=core?reinterpret_cast<vicehome::GetPrefix>(GetProcAddress(core,"vise_core_get_gameui_api")):nullptr;
            strip.configure(api,get);
            if(!strip.clear(api,now))return;
            logf("vice-home: refresh path %s",strip.routed?"rotating native pictures":"direct image fallback");
            started=true;
            const bool ok=vicehome::start(phone_theme.transport);
            auto initial=vicehome::report();
            logf("vice-home: %s, %u resource reads before first picture",ok?"native picture ready":
                "unsupported phone layout reader, home unchanged",initial.layouts);
        }
        const auto report=vicehome::report();
        if(report.count!=layouts){
            layouts=report.count;
            logf("vice-home: layout #%u, %s, %s",layouts,vicehome::reason(report.result),
                vicehome::selectable()?"selectable transport":"shortcut layout");
            disarm();observed=false;probe=refresh=0;
        }
        // Keep a missed resource distinct from a picture the game did not refresh.
        if(!missingReported && report.result==vicehome::Layout::pending && now>=lastHomeCheck){
            lastHomeCheck=now+200;
            int32_t raised=0;
            if(api.phone_is_open && api.phone_is_open(api.ctx,&raised)==VISE_OK && raised){
                logf("vice-home: phone raised, layout still pending, %u UI resources, %u partial matches",
                     report.layouts,report.landmarks);
                missingReported=true;
            }
        }
        if(report.result!=vicehome::Layout::installed && report.result!=vicehome::Layout::pending){
            hide(now);return;
        }
        const bool dock=vicehome::selectable();
        if(!allowed || phone_ui.opened || phone_ui.pending_until ||
           phone_glass.session || phone_glass.surface.id || phone_glass.surface.attached ||
           phone_glass.surface.closing || now<phone_changing_until || now<phone_glass.back_until || g_tenet.syncing()){
            waitForPlayer(now,dock,false);return;
        }
        if(!g_cfg.spotify || g_spotify_station<0 || !vice_phone_source() ||
           (!dock && (g_user_paused || (!g_active && !vice_extra_player()))) || (car && !our_live() && !g_custom_here)){
            waitForPlayer(now,dock,true);return;
        }
        if(!live && now<probe && row==Command::none)return;
        const auto fill=home.fill,clear=home.clear;
        const bool check=!live || now>=probe || !fresh(now,shown);
        const bool explicitRow=dock && row!=Command::none;
        const bool interactive=vicehome::ready() && home.read(api,check || explicitRow,dock);
        if(!interactive || (check && (home.fill!=fill || home.clear!=clear))){
            disarm();observed=false;
        }
        // Prepare on a track change, even with the phone down. This lets
        // the stock UI resolve an already populated image on its first frame.
        // All actions remain gated by the current interactive home snapshot.
        const bool web=vice_web_player();
        auto identity=[&](const fm::SpotifyState& m){
            return Identity{m.title,m.artist,web,m.playing,g_cur_x,m.tenet_session,m.song_id};
        };
        auto ready=[&](const fm::SpotifyState& m){
            return m.target==1 && m.found && (m.playing || dock) && m.current(web,now) && !m.title.empty() &&
                   fm::radio_web::enabled()==web;
        };
        if(now>=refresh || web!=previous.web || (interactive && !live) || explicitRow){
            const auto m=fm::spotify_state();
            if(!ready(m)){
                // Windows removes the YTM session briefly during a skip. Do
                // not replace a good frame with an idle prompt during that gap.
                const bool switching=lastTransport && now>=lastTransport && now-lastTransport<2200;
                waitForPlayer(now,dock,!switching);
                if(switching || !dock)probe=now+(switching?35:110);
                return;
            }
            const auto id=identity(m);
            if(id!=previous || title.empty()){
                title=clean(m.title,72);
                if(title.empty()){waitForPlayer(now,dock,true);if(!dock)probe=now+200;return;}
                if(id.song!=previous.song || id.title!=previous.title || id.artist!=previous.artist ||
                   id.web!=previous.web || id.feed!=previous.feed || id.session!=previous.session)forgetArt();
                previous=id;disarm();observed=false;
            }
            seekArt(m,now);
            refresh=now+(now<artDeadline?32:interactive?100:260);
        }
        // Give an encoded cover a brief chance to decode on a new track.
        // Late art can replace a record icon without losing the current input.
        if(!currentPicture && !art && now<artDeadline){
            probe=now+32;return;
        }
        if(!fresh(now,shown))shoulders={};
        const auto input=interactive?buttons(now):0u;
        if(dock)hint="buttons";
        else if(!observed || (!input && !keys.holding && now>=keys.after))
            hint=g_last_input.keyboard?"K":xbox_names()?"RS":"R3";
        auto r=R::unavailable;
        const bool old=strip.visible && strip.prepared && strip.caption==title && strip.dark==phone_theme.sunset && strip.hint==hint && strip.art==art;
        try{r=strip.compose(api,phone_glass.worker,title,hint,phone_theme.sunset,now,art);}
        catch(...){r=R::unavailable;}
        const bool stillCurrent=r==R::waiting && currentPicture && strip.visible && strip.failures<4;
        if(r!=R::ready && !stillCurrent){
            disarm();
            if(r==R::unavailable || strip.failures>=4){
                if(!problemAt || now-problemAt>5000){
                    logf("vice-home: phone picture unavailable, controls off");problemAt=now;
                }
                hide(now);probe=now+600;
            }else probe=now+(interactive?16:70);
            return;
        }
        if(r==R::ready){
            currentPicture=true;
            noteFrame(interactive);
            if(!old)logf("vice-home: %s native picture prepared (%s)",web?"YouTube Music":"Spotify",
                art?"album art":"station mark");
        }
        if(!interactive){probe=now+95;return;}
        if(!observed || observedDot!=home.notification){
            logf("vice-home: %s, native home active, %s, %s",web?"YouTube Music":"Spotify",
                 home.notification?"unread badge":"no badge",hint);
            observed=true;observedDot=home.notification;
        }
        if(!fresh(now,shown))keys={};
        if(check)probe=now+100;
        live=true;shown=now;
        const auto shortcut=keys.poll(true,input,now);
        const auto cmd=explicitRow?row:shortcut;
        if(cmd==Command::none || now<afterAction)return;
        if(explicitRow && (home.fill!=buttonHome.fill || home.clear!=buttonHome.clear))return;
        const auto m=fm::spotify_state();
        if(!ready(m) || identity(m)!=previous || !vicehome::ready() || !home.read(api,true,explicitRow) ||
           home.fill!=fill || home.clear!=clear){
            disarm();refresh=probe=0;return;
        }
        using Act=vicephone::Action;
        const bool playing=previous.playing && !g_user_paused;
        afterAction=now+260;
        if(cmd==Command::next || cmd==Command::previous)lastTransport=now;
        logf("vice-home: %s requested (%s)",cmd==Command::next?"next":cmd==Command::previous?"previous":
            playing?"pause":"play",explicitRow?"selected button":"shortcut");
        phone_transport(cmd==Command::next?Act::next:cmd==Command::previous?Act::previous:Act::play,
                        car,now,true,playing);
        refresh=0;
    }
} music_bubble;
