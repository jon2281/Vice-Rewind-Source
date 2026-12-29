bool ad_break_tick(const vise::game::NativeInvoker& inv, double dt, bool controls_busy)
{
    constexpr float kSongMin = 100.f, kSkipMax = 7200.f;
    static uint32_t s_item = 0;
    auto& scan=vice_break.scan;
    auto& window=vice_break.window;
    const auto clock=GetTickCount64();
    static double s_time = 0.0, s_wait = 0.0, s_heard = 0.0, s_unheard = 0.0;
    static bool s_unmatched=false;
    static unsigned s_rolled = 0, s_song_at_hold = 0;
    static const fm::RadioEngine* s_rolled_eng = nullptr;
    static fm::RadioEngine* s_eng = &g_engine;   // the break's station: its player, its name in the game
    static uint32_t s_hash = fm::kCustomHash;
    // The station in your car: 0 = Custom, n = your station n (-1: none).
    const auto tuned = [] { return our_live() ? (g_cur_x >= 0 ? g_cur_x + 1 : 0) : -1; };
    const auto on_air_here = [&] { return g_break_station >= 0 && tuned() == g_break_station; };
    const auto songs_only = [&](bool on) { inv.call<void>(N::AUDIO::_SET_RADIO_STATION_MUSIC_ONLY, s_hash, on); };
    const auto item = [&] { return inv.call<uint32_t>(N::AUDIO::GET_CURRENT_TRACK_SOUND_NAME, s_hash); };
    const auto length = [&] { return inv.call<float>(N::AUDIO::_GET_CURRENT_TRACK_DURATION, s_hash); };
    const auto skip = [&] {
        const float left = inv.call<float>(N::AUDIO::_GET_CURRENT_TRACK_TIME_REMAINING, s_hash);
        const bool valid=left>0.f && left<kSkipMax;
        const bool advanced=valid && inv.call<bool>(N::AUDIO::_SKIP_RADIO_STATION_FORWARD, s_hash, left + 0.2f);
        if(g_break==BreakState::searching){
            ++scan.requests;
            if(!valid)++scan.noClock;
            else if(!advanced)++scan.refused;
        }
        s_wait = 0.12;
        s_heard = s_unheard = 0.0;
    };
    // An unsuccessful search never owns a skip, even for random breaks.
    const auto release = [&](bool aired) {
        if (!g_ad_hold) return;
        s_unmatched=!aired;
        if(!aired)vice_break.news=false;
        g_ad_hold = false;
        if (aired && !window.quiet(clock) && viceair::BreakPolicy::advance(vice_break.timed,
            s_eng->now_playing_seq()==s_song_at_hold,on_air_here() && !g_user_paused)) s_eng->next_track();
    };
    // The station's own table back: from here on the game picks your music again.
    const auto own_table = [&] {
        songs_only(true);
        fm::real_station_break_end();
    };
    if(g_game_paused && g_break!=BreakState::idle)return true;
    s_time += dt;
    s_wait -= dt;
    if (g_break == BreakState::searching) g_break_quiet = 0.2;
    else if (g_break_quiet > 0.0) g_break_quiet=std::max(0.,g_break_quiet-dt);
    switch (g_break) {
    case BreakState::idle: {
        const int chance = std::clamp(g_cfg.ad_breaks, 0, 100);
        const int t = tuned();
        if ((!chance && vice_break.pending<0) || !g_game_sound || t < 0 || g_user_paused || g_game_paused ||
            controls_busy || window.quiet(clock) || vice_break.blocked || fm::dj::host.busy()) {
            if(vice_break.pending>=0)logf("vice-news: request cancelled before search (%s)",
                !g_game_sound || t<0?"station changed":g_user_paused || g_game_paused?"paused":
                controls_busy?"controls active":window.quiet(clock)?"transport":"voice or DJ");
            vice_break.pending=-1;
            return false;
        }
        if(t>0 && g_extras[t-1].name=="Vice Air News") return false;
        fm::RadioEngine& e = cur_engine();
        const fm::NowPlaying np = e.now_playing();
        const unsigned seq = e.now_playing_seq();
        const bool requested=vice_break.pending>=0;
        const bool timed = vice_break.claim(t,e.station_index(),seq) && window.allowed(clock) && g_cfg.dj_enabled && g_cfg.dj_news_minutes>0;
        if(requested && !timed)logf("vice-news: request expired before search (track, station or settings changed)");
        if (!timed && (np.len_s < 20.0 || np.pos_s <= 0.0 || np.len_s - np.pos_s > 1.0 || (seq == s_rolled && &e == s_rolled_eng)))
            return false;
        s_rolled = seq;   // one roll per song
        s_rolled_eng = &e;
        static std::mt19937 s_rng{(unsigned)GetTickCount64()};
        if (!timed && (int)(s_rng() % 100) >= chance) return false;
        s_eng = &e;
        s_hash = t == 0 ? fm::kCustomHash : g_extras[t - 1].hash;
        if (!fm::real_station_break_begin(t)) {
            if(timed)window.miss(clock);
            logf("break: skipped (the native station isn't ready for one)");
            return false;
        }
        vice_break.timed=timed;
        vice_break.news=false;
        dj_schedule.reaction=false;
        g_break_station = t;
        g_ad_hold = true;
        s_song_at_hold = seq;
        s_time = s_wait = 0.0;
        s_heard=s_unheard=0.;
        scan.start(item());
        g_break_quiet=0.2; // silence the *first* search frame as well
        logf("break: %s on %s",timed?"timed news":"random break",
             t == 0 ? "Custom" : g_extras[t - 1].name.c_str());
        songs_only(false);
        g_break = BreakState::searching;
        return true;
    }
    case BreakState::searching: {
        if (!on_air_here() || controls_busy || window.quiet(clock) || g_user_paused ||
            s_eng->now_playing_seq()!=s_song_at_hold ||
            (vice_break.timed && (vice_break.blocked || !g_cfg.dj_enabled || !g_cfg.dj_news_minutes))) {
            logf("break: search cancelled (station, track or controls changed)");
            own_table();
            release(false);
            s_time=0.;
            g_break = BreakState::back;
            return true;
        }
        const uint32_t h = item();
        const float len=h && (h!=scan.last || !scan.classified)?length():0.f;
        if (scan.examine(h,len)) {
            const bool known = std::binary_search(std::begin(kKnownItems), std::end(kKnownItems), h);
            if (vice_break.accept(known,h,clock)) {
                logf("break: %s %08x, %.0f s, after %d changes and %.1f s", known ? "an advert" : "news candidate", h, len, scan.changed, s_time);
                if(!known)window.found();
                s_item = h;
                s_time = 0.0;
                g_break_quiet=0.; // don't cut off the first words
                own_table();   // it plays on; what follows it comes from the station's own table: your music
                g_break = BreakState::on_air;
                return true;
            }
            ++scan.filtered;
        }
        if (scan.done(s_time,s_wait)) {
            const unsigned backoff=vice_break.timed?window.miss(clock):0;
            logf("break: no match in %.1f s (attempts %d, changes %d, length %d, filtered %d, no clock %d, rejected %d, retry floor %u s); resume same track",
                 s_time,scan.requests,scan.changed,scan.wrongLength,scan.filtered,scan.noClock,scan.refused,backoff);
            own_table();
            release(false);
            s_time = 0.0;
            g_break = BreakState::back;
        } else if (scan.maySkip(s_time,s_wait)) skip();
        return true;
    }
    case BreakState::on_air: {
        const uint32_t h = item();
        if (!on_air_here()) {
            logf("break: you left the station");
        } else if ((h && h != s_item) || s_time > 125.0) {
            if(s_time<1.25){
                if(vice_break.timed)window.miss(clock);
                logf("break: candidate lost after %.2f s, no DJ reaction",s_time);
            }else logf("break: over after %.1f s", s_time);
        } else return true;
        release(on_air_here() && s_time>=1.25);
        s_time = 0.0;
        g_break = BreakState::back;
        return true;
    }
    case BreakState::back:
    default:
        // Get the station back to its own song. After a search that found nothing, the item passed by last can still be
        // on (a game song or a line of the DJ's): skip it until the station's voice plays your music again.
        if (on_air_here() && s_time < 4.0 && s_heard < 0.2) {
            // The final search result can start late, just as the radio is
            // unmuted. Keep rejected audio quiet until the custom mixer
            // returns. Never rely on a missing mixer callback indefinitely.
            if(s_unmatched && s_time<0.80 && s_heard<=0.)g_break_quiet=0.06;
            if (s_wait > 0.0) return true;
            const bool song = length() >= kSongMin;
            if (song && fm::game_audio_custom_heard(60, g_break_station)) {
                s_heard += dt;
                if(s_unmatched)g_break_quiet=0.;
            }
            else { s_heard = 0.0; s_unheard += dt; }
            if (!song || s_unheard > 0.7) skip();
            return true;
        }
        if(on_air_here() && s_heard>=0.2)logf("break: back to your music after %.1f s (mixer confirmed)",s_time);
        else logf("break: handoff ended after %.1f s (%s)",s_time,on_air_here()?"mixer unconfirmed":"left station");
        g_break_quiet=0.;
        dj_schedule.reaction=vice_break.news && on_air_here() && !vice_break.blocked && g_cfg.dj_enabled;
        g_break = BreakState::idle;
        g_break_station = -1;
        return false;
    }
}
