#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
namespace fm::vice_transport {
using Ms=std::uint64_t;
// An explicit phone Play may lift a pause made in the desktop app. Bind it
// to the exact source, track and RadioWeb instance for at most one second.
struct ExplicitPlay {
    unsigned source=0,song=0,pid=0;
    Ms created=0,at=0;
    bool consume(Ms now,unsigned active,unsigned current,unsigned app,Ms start,bool permitted){
        const bool ok=permitted && song && at && now>=at && now-at<=1000 &&
           source==active && song==current && pid==app && created==start;
        *this={};return ok;
    }
};
// A selection or mixer lease isn't a playback receipt. In particular, a paused
// Chrome session can still belong to the active, audible Custom station.
constexpr bool pauseButton(bool same,bool running,bool manuallyPaused,bool fresh,bool playing){
    return same && running && !manuallyPaused && fresh && playing;
}
constexpr bool heldSkip(bool web,bool selected,bool directAction,bool customLive,bool blocked){
    return web && selected && directAction && customLive && !blocked;
}
// A delayed 'playing' report immediately following our own pause is not an
// external Play. Acknowledge a real pause and require a newer playing sample.
struct PauseReceipt {
    Ms pauseBegan=0, pausedAt=0;
    bool tick(bool ours,bool selected,Ms now,Ms sample,bool playing,bool permitted){
        if(!ours || !selected){*this={};return false;}
        if(!pauseBegan)pauseBegan=now;
        if(!sample || sample<pauseBegan || sample>now || now-sample>1400)return false;
        if(!playing){pausedAt=sample;return false;}
        if(!pausedAt || sample<=pausedAt || sample-pauseBegan<350 || !permitted)return false;
        *this={};return true;
    }
};
enum class Player { absent, pending, paused, playing, ambiguous };
enum class Step { wait, control, play, confirm, unavailable, ambiguous, timeout };
struct Activation {
    Ms start=0;
    bool issued=false;
    static constexpr Ms maxWait=6500;
    Step poll(Player status,Ms now) const {
        if(!start || now<start || now-start>=maxWait)return Step::timeout;
        if(status==Player::ambiguous)return Step::ambiguous;
        if(status==Player::playing)return Step::confirm;
        if(issued || status==Player::pending)return Step::wait;
        if(status==Player::paused)return Step::play;
        // A player may briefly lose its media session during a skip.
        if(now-start<550)return Step::wait;
        return Step::control;
    }
};
inline bool playLabel(std::wstring_view s){
    return s==L"Play" || s==L"Play (k)" || s==L"Play (K)";
}
inline bool playerWindow(std::wstring_view title){
    constexpr std::wstring_view suffix=L" - YouTube Music";
    return title==L"YouTube Music" || (title.size()>suffix.size() && title.ends_with(suffix));
}
// Restrict the cold start to a loaded player (track elapsed / duration).
// Text in a card or a playlist cannot qualify, even if it is named 'Play'.
inline bool durationLabel(std::wstring_view text){
    if(text.empty() || text.size()>36)return false;
    const auto slash=text.find(L'/');
    if(slash==text.npos)return false;
    auto parse=[](std::wstring_view part){
        int total=0,field=0,n=0,sep=0;
        while(!part.empty() && (part.front()==L' ' || part.front()==0xa0))part.remove_prefix(1);
        while(!part.empty() && (part.back()==L' ' || part.back()==0xa0))part.remove_suffix(1);
        for(wchar_t c:part){
            if(c==L':'){
                if(!n || (sep && (n!=2 || field>=60)) || ++sep>2)return -1;
                total=total*60+field;n=field=0;
            }else if(c>=L'0' && c<=L'9' && ++n<=3)field=field*10+int(c-L'0');
            else return -1;
        }
        return sep && n==2 && field<60 ? total*60+field : -1;
    };
    auto elapsed=parse(text.substr(0,slash)),len=parse(text.substr(slash+1));
    return elapsed>=0 && len>0 && elapsed<=len;
}
// Only accumulate tightly spaced held inputs. Never cross into the next song
// or use a stale player position across a route change or a new song.
struct Seek {
    unsigned song=0;
    Ms sent=0;
    double last=0, length=0;
    bool awaiting=false;
    enum class Receipt { wait, confirmed, expired, changed };
    double plan(unsigned id,Ms now,double current,double duration,double low,double high,int ms) const {
        if(!id || !ms || !std::isfinite(current) || !std::isfinite(duration) ||
           !std::isfinite(low) || !std::isfinite(high) || duration<1 || duration>86400 ||
           current < -0.5 || current>duration+1)return -1;
        low=std::max(0.,low);
        high=std::min(duration-.15,high>low?high:duration);
        if(high<=low)return -1;
        const bool burst=awaiting && id==song && sent && now>=sent && now-sent<=650 &&
                         std::abs(duration-length)<.25;
        const double from=burst?last+double(now-sent)/1000.:current;
        return std::clamp(from+double(ms)/1000.,low,high);
    }
    void accepted(unsigned id,Ms now,double target,double duration){
        *this={id,now,target,duration,true};
    }
    Receipt poll(unsigned id,Ms now,bool newer,bool playing,double position,double duration){
        if(!awaiting)return Receipt::wait;
        if(song!=id || now<sent || !playing || std::abs(duration-length)>.25){
            *this={};return Receipt::changed;
        }
        if(now-sent>2200){*this={};return Receipt::expired;}
        const double expect=std::min(duration,last+double(now-sent)/1000.);
        if(newer && std::isfinite(position) && std::abs(position-expect)<.65){
            *this={};return Receipt::confirmed;
        }
        return Receipt::wait;
    }
};
} // namespace fm::vice_transport
