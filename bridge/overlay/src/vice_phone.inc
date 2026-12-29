// Script tick only. Share the radio's selected session and its one playback worker.
// No tokens, browser tabs, credentials, memory patches or second audio source.
vicephone::Panel phone_ui;
vicephone::Handset phone_glass;
vicephone::Theme phone_theme;
std::array<vicephone::Favorites,4> phone_lists;
auto& phone_saved=phone_lists[0];
bool phone_saved_ready=false,phone_loaded=false;
size_t phone_revision=0;
vicephone::Matches phone_results;

uint64_t phone_changing_until=0,phone_replay_after=0;
bool phone_replay_ready(const vicephone::Favorite& item,uint64_t now,bool car){
    if(now<phone_changing_until || !g_cfg.spotify || item.youtube!=vice_web_player() ||
       fm::radio_web::enabled()!=item.youtube || g_spotify_station<0 ||
       !vice_phone_source() || (car && !our_live() && !g_custom_here))return false;
    const auto media=fm::spotify_state();
    return media.target==1 && media.found && media.len_s>0 && media.len_s<86400 &&
        media.pos_s>=0 && media.title==item.title && media.artist==item.artist;
}
bool phone_portable=false;
#include "vice_switch.inc"


bool phone_transport(vicephone::Action cmd,bool car,uint64_t now,bool quick=false,bool playing=false){
    using Act=vicephone::Action;
    vice_break.transport(now);
    fm::spotify_phone_cancel_resume();
    auto notify=[&](const char* text,uint64_t at){
        if(!quick)phone_ui.note(text,at);
        else logf("vice-home: %s",text);
    };
    if(car && !our_live() && !g_custom_here){
        notify("Tune the car radio to Custom",now);return true;
    }
    const bool same=vice_phone_source();
    if(quick && !same)return false;
    const auto state=fm::spotify_state();
    const bool web=vice_web_player();
    const bool actual=state.target==1 && state.found && state.current(web,now) &&
                      web==fm::radio_web::enabled();
    const bool commanded=quick?playing:fm::vice_transport::pauseButton(
        same,g_active || vice_extra_player(),g_user_paused,actual,state.playing);
    if(cmd==Act::play && commanded){
        g_user_paused=true;phone_portable=false;
        notify("Paused",now);logf("vice-phone: pause");return true;
    }
    if(!quick && cmd==Act::play && web){
        phone_start.begin(false,car,now);return true;
    }
    if(web && !fm::radio_web::from_shortcut().pid){
        notify("Open YouTube Music - Radio",now);return true;
    }
    if(!same && !g_engine.select_station(g_spotify_station)){
        notify("Enable this source in Settings",now);return true;
    }
    if(!(vice_extra_player()?cur_engine().request_media():request_selected_player(true))){notify("Player unavailable",now);return true;}
    if(cmd==Act::play){
        if(same && actual && !state.playing)fm::spotify_phone_resume(state);
        g_user_paused=false;
        phone_portable=!car && !g_custom_here;
        notify("Play requested",now);
        logf("vice-phone: play (%s)",phone_portable?"portable":"radio");
    } else {
        const auto st=fm::spotify_state();
        if(!same || !st.found || st.target!=1 || !st.current(web,now) || fm::radio_web::enabled()!=web){
            notify("Start a song in the player first",now);return true;
        }
        const bool next=cmd==Act::next;
        if(web && phone_stream_safe){
            resume_after_pause("YouTube Music track request");
            phone_portable=!car && !g_custom_here;
        }
        if(next)cur_engine().next_track();else cur_engine().prev_track();
        g_np.skipped(g_cur_x,now);
        logf("vice-phone: %s track",next?"next":"previous");
        notify(next?"Next requested":"Previous requested",now);
    }
    return true;
}

bool service_music_phone(const vise::game::NativeInvoker& inv,vise::NativeHandle veh,vise::NativeHandle ped,bool focused,bool allowed,bool car,uint64_t now,bool transportOwned){
    using Act=vicephone::Action;
    if(car || !g_cfg.spotify || !vice_phone_source())phone_portable=false;
    if(!phone_ui.prepare(now,[](const char *fmt,int status=0){logf(fmt,status);})){
        if(phone_start.ticket)phone_start.finish(false);
        return false;
    }
    const bool was=phone_ui.opened;
    // Shield only the accept mappings while the *actual* Vice Air icon is
    // selected. The raw keyboard/controller edge is still available to poll.
    // A full handset shield follows only if we win the overlay claim.
    if(!was)phone_ui.protectedSelect=!transportOwned && phone_ui.protectAccept(allowed,focused,g_pad_now);
    if(!was && phone_ui.protectedSelect){
        using vise::game::joaat32;
        for(const auto hash:{joaat32("INPUT_FRONTEND_ACCEPT"),joaat32("INPUT_GAME_MENU_ACCEPT"),
                             joaat32("INPUT_SCRIPT_RDOWN")})
            inv.invoke_void(vise::natives::PAD::DISABLE_CONTROL_ACTION,0,hash,false);
    }
    auto cmd=phone_ui.poll(allowed,g_pad_now,now,focused,transportOwned);
    if(phone_ui.opened)fm::radio_web::phone_scan_until.store(now+1100);
    if(phone_start.ticket){
        phone_start.poll(inv,veh,ped,car,allowed && focused,now);
        // One tap means one transport action, including the completion frame.
        cmd=Act::none;
    }
    if(phone_ui.paused_since)return true;
    if(cmd==Act::open)logf("vice-phone: opened (%s, %s, %s)",car?"vehicle":"on foot",
        phone_ui.fallback?"selected icon":"tile event",phone_ui.protectedSelect?"accept protected":"native accept");
    if(was && !phone_ui.opened)logf("vice-phone: closed (%s, %llu ms)",phone_ui.reason,
        static_cast<unsigned long long>(now>=phone_ui.launch?now-phone_ui.launch:0));
    if(!phone_ui.opened)return was;
    phone_theme.load(g_dir);
    if(!phone_loaded && !g_dir.empty()){
        phone_saved_ready=true;
        for(unsigned slot=0;slot<phone_lists.size();++slot)
            if(!phone_lists[slot].load(g_dir,slot))phone_saved_ready=false;
        phone_loaded=true;
        if(!phone_saved_ready)logf("vice-phone: local favorites unavailable");
    }
    if(cmd==Act::none || cmd==Act::open || !phone_glass.surface.attached || phone_glass.surface.closing)return true;
    phone_ui.refresh=0;
    const bool in_menu=phone_ui.nav.menu;
    auto& list=phone_lists[phone_ui.nav.playlist];
    if(phone_ui.nav.library)phone_results.update(phone_ui.nav,list.list(),phone_revision);
    cmd=phone_ui.nav.route(cmd,vice_web_player(),phone_results.ids.size());
    if(cmd==Act::none){
        phone_ui.note_end=0;
        if(in_menu!=phone_ui.nav.menu)logf("vice-phone: %s",phone_ui.nav.menu?"player controls":"now playing");
        return true;
    }
    if(cmd==Act::exportList){
        const bool ok=phone_saved_ready && vicephone::export_page(g_dir,phone_lists);
        phone_ui.note(ok?"Playlist page updated on PC":"Could not export playlists",now);
        logf("vice-phone: local playlist page %s",ok?"updated":"unavailable");
        return true;
    }
    if(cmd==Act::eraseSaved || cmd==Act::addMix || cmd==Act::replay){
        const auto& screen=phone_ui.view;
        const auto i=phone_ui.nav.index;
        if(!phone_saved_ready || i>=phone_results.ids.size() || !screen.library || screen.searching ||
           screen.query!=phone_ui.nav.query ||
           screen.index!=i || screen.playlist!=phone_ui.nav.playlist || screen.revision!=phone_revision){
            phone_ui.note("Check the selected song",now);return true;
        }
        const auto item=list.list()[phone_results.ids[i]];
        if(cmd==Act::replay){
            if(now<phone_replay_after)return true;
            if(!screen.canReplay || !phone_replay_ready(item,now,car)){
                phone_ui.note("Load this song in the player first",now);return true;
            }
            if(!(vice_extra_player()?cur_engine().request_media():request_selected_player(true))){
                phone_ui.note("Player unavailable",now);return true;
            }
            g_user_paused=false;phone_portable=!car && !g_custom_here;
            // Existing transport clamps a negative seek to the start. Do not skip tracks.
            phone_replay_after=now+1500;
            fm::spotify_seek_by(-86400000);
            phone_ui.note("Replay requested",now);
            logf("vice-phone: matching track replay requested");
            return true;
        }
        if(cmd==Act::addMix){
            const unsigned mix=phone_ui.nav.mix;
            auto& target=phone_lists[mix];
            if(screen.mix!=mix){phone_ui.note("Check the selected mix",now);return true;}
            if(target.has(item)){phone_ui.note("Already in this mix",now);return true;}
            if(target.toggle(item)){
                ++phone_revision;
                phone_ui.note("Added to Mix "+std::to_string(mix),now);
            }else phone_ui.note("Could not update mix",now);
        }else if(screen.confirmRemove){
            if(list.toggle(item)){
                if(i && i+1>=phone_results.ids.size())--phone_ui.nav.index;
                ++phone_revision;
                phone_ui.note("Removed from this list",now);
            }else phone_ui.note("Could not update list",now);
        }
        return true;
    }
    if(cmd==Act::theme){
        const bool saved=phone_theme.toggle();
        const char *name=phone_theme.sunset?"Sunset":"White";
        phone_ui.note(std::string(name)+(saved?" theme":" (session only)"),now);
        logf("vice-phone: %s theme (%s)",name,saved?"saved":"session only");
        return true;
    }
    if(g_spotify_station<0 || !g_cfg.spotify){
        phone_ui.note("Enable Spotify / YouTube Music",now);return true;
    }
    if(now<phone_changing_until){phone_ui.note("Switching player",now);return true;}
    if(cmd==Act::change){
        fm::spotify_phone_cancel_resume();
        vice_break.transport(now);
        const bool web=vice_web_player();
        if(!web){phone_start.begin(true,car,now);return true;}
        const auto scan=fm::radio_web::phone_sessions.load();
        if(!vicephone::fresh(scan,now)){
            phone_ui.note("Checking players. Try again",now);return true;
        }
        if(!vicephone::ready(scan,web)){
            phone_ui.note(web?"Play a song in Spotify first":"Play in YouTube Music first",now);
            logf("vice-phone: target not ready, kept current source");return true;
        }
        if(car && g_started_separate && (vice_extra_player() || g_moved_sources.count(g_spotify_station))){
            if(vice_tune_app(inv,veh,ped,!web)){
                phone_changing_until=now+1550;
                phone_ui.note("Switching station",now);
            } else phone_ui.note("Select the station on the wheel",now);
            return true;
        }
        std::lock_guard<std::recursive_mutex> lock(g_pause_menu_mu);
        const auto err=save_option(*fm::menu::field("dj_youtube_web"),web?"1":"0",web?"0":"1");
        phone_ui.note(err.empty()?"Switching player":"Check Music player in Settings",now);
        if(err.empty())logf("vice-phone: selected %s",web?"Spotify":"YouTube Music");
        return true;
    }
    if(car && g_x_live && !vice_extra_player()){
        phone_ui.note("Tune to a music app station",now);return true;
    }
    if(cmd==Act::shuffle || cmd==Act::repeat || cmd==Act::heart){
        const auto st=fm::spotify_state();
        const bool web=vice_web_player();
        if(!vice_phone_source() || !st.found || st.target!=1 ||
           fm::radio_web::enabled()!=web || st.title.empty() || phone_ui.view.title!=st.title ||
           phone_ui.view.artist!=st.artist || phone_ui.view.youtube!=web){
            phone_ui.note("Play a song in the selected app",now);return true;
        }
        if(cmd==Act::heart){
            if(!phone_saved_ready || !phone_ui.view.likeAvailable){
                phone_ui.note("Local favorites unavailable",now);return true;
            }
            const vicephone::Favorite item{web,st.title,st.artist};
            const bool liked=phone_saved.has(item);
            if(liked!=phone_ui.view.liked){phone_ui.note("Track changed. Try again",now);return true;}
            if(phone_saved.toggle(item)){
                ++phone_revision;
                phone_ui.note(liked?"Removed from this PC":"Saved on this PC",now);
                logf("vice-phone: local favorite %s",liked?"removed":"saved");
            }else phone_ui.note("Could not update saved list",now);
            return true;
        }
        if(cmd==Act::shuffle){
            const int state=fm::spotify_phone_shuffle(web);
            if(state<0){phone_ui.note("Set shuffle in your music app",now);return true;}
            if(state!=phone_ui.view.shuffle){phone_ui.note("Shuffle changed. Try again",now);return true;}
            const bool queued=fm::spotify_phone_set_shuffle(web,state==0);
            phone_ui.note(queued?"Shuffle requested":"Check shuffle in the player",now);
            logf("vice-phone: shuffle %s",queued?"requested":"unavailable");
        }else{
            fm::spotify_repeat(!st.repeat,g_cfg.repeat_count);
            phone_ui.note(st.repeat?"Stop repeat requested":"Repeat requested",now);
            logf("vice-phone: repeat requested");
        }
        return true;
    }
    return phone_transport(cmd,car,now);
}

void refresh_music_phone(bool car,bool portable,uint64_t now){
    if(!phone_ui.opened || now<phone_ui.refresh)return;
    vicephone::View v{};
    v.sunset=phone_theme.sunset;
    v.menu=phone_ui.nav.menu;
    v.row=phone_ui.nav.row;
    v.youtube=vice_web_player();
    v.xbox=xbox_names();
    v.playlist=phone_ui.nav.library?phone_ui.nav.playlist:0;
    const auto& items=phone_lists[v.playlist].list();
    v.total=items.size();
    v.mix=phone_ui.nav.mix;
    v.revision=phone_revision;
    v.libraryReady=phone_saved_ready;
    v.library=phone_ui.nav.library;
    if(v.library){
        phone_results.update(phone_ui.nav,items,phone_revision);
        const auto& ids=phone_results.ids;
        v.total=ids.size();
        v.searching=phone_ui.nav.searching;
        v.query=phone_ui.nav.query;
        v.cursor=phone_ui.nav.cursor;
        v.index=phone_ui.nav.index;
        if(!v.searching && v.index<v.total)v.canReplay=phone_replay_ready(items[ids[v.index]],now,car);
        v.confirmRemove=phone_ui.nav.confirmRemove;
        if(!v.playlist && v.index<v.total){
            const auto& prev=phone_ui.view;
            if(prev.library && !prev.playlist && prev.revision==v.revision && prev.index==v.index && prev.query==v.query)v.members=prev.members;
            else for(unsigned m=1;m<4;++m)v.members[m]=phone_lists[m].has(items[ids[v.index]]);
        }
        const auto first=v.index-v.index%v.perPage;
        for(size_t i=first;i<v.total && i-first<v.perPage;++i){
            const auto& item=items[ids[i]];
            v.saved[i-first]={item.youtube,item.title,item.artist};
        }
        phone_ui.present(std::move(v),now);
        return;
    }
    if(v.menu){
        const auto scan=fm::radio_web::phone_sessions.load();
        v.players=vicephone::fresh(scan,now)?int(scan&3u):-1;
    }
    const bool source=vice_phone_source() && g_spotify_station>=0 && g_cfg.spotify;
    const auto media=fm::spotify_state();
    const bool pending=phone_start.ticket || now<phone_changing_until || fm::radio_web::enabled()!=v.youtube;
    const bool ready=source && !pending && media.target==1 && media.found && media.current(v.youtube,now);
    if(ready){
        if(v.menu && !media.title.empty()){
            v.shuffle=fm::spotify_phone_shuffle(v.youtube);
            v.repeat=media.repeat;
        }
        v.title=media.title;v.artist=media.artist;
        if(!v.menu && !v.title.empty() && phone_saved_ready){
            v.likeAvailable=true;
            const auto& prev=phone_ui.view;
            v.liked=(prev.likeAvailable && prev.revision==v.revision && prev.youtube==v.youtube &&
               prev.title==v.title && prev.artist==v.artist)?prev.liked:phone_saved.has({v.youtube,v.title,v.artist});
        }
        v.playing=media.playing && !g_user_paused && (g_active || vice_extra_player());
        if(media.len_s>0){v.progress=float(media.pos_s/media.len_s);v.elapsed=media.pos_s;v.duration=media.len_s;}
        if(!v.menu && g_cfg.cover_art && media.art && !media.title.empty()){
            const auto key="m:"+media.title+'\x1f'+media.artist+'\x1f'+std::to_string(reinterpret_cast<size_t>(media.art.get()));
            v.cover=g_cover.tick(key,{},media.art,"Vice Air phone artwork");
            static std::weak_ptr<const fm::CoverImage> last;
            if(v.cover && last.lock()!=v.cover){
                logf("vice-phone: artwork ready (%d x %d)",v.cover->w,v.cover->h);
                last=v.cover;
            }
        }
    }
    if(phone_start.ticket)v.mode="STARTING YOUTUBE MUSIC";
    else if(pending)v.mode="SWITCHING PLAYER";
    else if(car && !our_live() && !g_custom_here)v.mode="TUNE TO CUSTOM";
    else if(!source)v.mode="PRESS PLAY TO SELECT";
    else if(!ready)v.mode=v.youtube?"PRESS PLAY TO RESUME":"START A SONG IN THE APP";
    else v.mode=std::string(car?"IN CAR":portable?"ON FOOT":g_custom_here?"RADIO":"ON FOOT")+
        (v.playing?"  /  PLAYING":"  /  PAUSED");
    phone_ui.present(std::move(v),now);
}
