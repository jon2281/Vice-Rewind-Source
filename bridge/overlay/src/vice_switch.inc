// Included by vice_phone.inc. A single explicit press owns a short request.
// Keep the selected player, pause flag and saved preference intact until
// Windows confirms playback on the isolated RadioWeb player.
bool phone_stream_safe=false;
struct PhoneStart {
    uint64_t ticket=0;
    fm::radio_web::Binding player{};
    bool switching=false,vehicle=false;
    int station=-1,extra=-1;
    void finish(bool accepted){
        fm::radio_web::launch.end(ticket,accepted);
        *this={};
        phone_ui.refresh=0;
    }
    void begin(bool change,bool car,uint64_t now){
        if(ticket)return;
        if(!phone_stream_safe){phone_ui.note("Wait until playback is available",now);return;}
        if(car && !our_live() && !g_custom_here){phone_ui.note("Tune the car radio to Custom",now);return;}
        if(car && g_x_live && !vice_extra_player()){phone_ui.note("Tune to a music app station",now);return;}
        const auto b=fm::radio_web::from_shortcut();
        if(!b.pid){phone_ui.note("Open YouTube Music - Radio",now);return;}
        const auto id=fm::radio_web::launch.begin(b,now);
        if(!id){phone_ui.note("Player busy. Try again",now);return;}
        ticket=id;player=b;switching=change;vehicle=car;
        station=g_engine.station_index();extra=g_cur_x;
        phone_ui.note("Starting YouTube Music",now);
        logf("vice-web: %s requested by phone",change?"switch and play":"play");
    }
    void poll(const vise::game::NativeInvoker& inv,vise::NativeHandle veh,vise::NativeHandle ped,
              bool car,bool allowed,uint64_t now){
        using Result=fm::radio_web::Outcome;
        if(!ticket)return;
        if(!allowed || !phone_ui.opened || phone_ui.paused_since || !phone_stream_safe ||
           !phone_glass.surface.attached || phone_glass.surface.closing || !g_cfg.spotify ||
           g_spotify_station<0 || car!=vehicle || (car && !our_live() && !g_custom_here) ||
           g_cur_x!=extra || g_engine.station_index()!=station || vice_web_player()==switching){
            finish(false);logf("vice-web: cancelled on screen or radio change");return;
        }
        const auto result=fm::radio_web::launch.poll(ticket,now);
        if(result==Result::starting)return;
        if(result!=Result::ready || !fm::radio_web::same_binding(player,fm::radio_web::from_shortcut())){
            phone_ui.note(result==Result::ambiguous?"Use one RadioWeb window":
                          result==Result::timeout?"Player didn't respond":
                          result==Result::declined?"Check playback in RadioWeb":"Queue a song in RadioWeb",now);
            finish(false);logf("vice-web: kept current player");return;
        }
        bool ok=false;
        if(switching){
            if(car && g_started_separate && (vice_extra_player() || g_moved_sources.count(g_spotify_station))){
                ok=vice_tune_app(inv,veh,ped,true);
            }else{
                std::lock_guard<std::recursive_mutex> lock(g_pause_menu_mu);
                ok=save_option(*fm::menu::field("dj_youtube_web"),"0","1").empty();
            }
        }else if(vice_phone_source() || g_engine.select_station(g_spotify_station)){
            ok=vice_extra_player()?cur_engine().request_media():request_selected_player(true);
        }
        if(ok){
            g_user_paused=false;phone_portable=!car && !g_custom_here;
            if(switching)phone_changing_until=now+1550;
            phone_ui.note("YouTube Music",now);
            logf("vice-phone: %s YouTube Music",switching?"selected":"resumed");
        }else phone_ui.note("Check player or radio station",now);
        finish(ok);
    }
};
PhoneStart phone_start;
