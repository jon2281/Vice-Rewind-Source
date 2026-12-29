#pragma once
#include "tenet_reader.hpp"
#include "tenet_media.hpp"
#include "tenet_reactions.hpp"
#include "radio_engine.hpp"
#include "game_audio.hpp"

namespace vice_tenet {
class Listener {
    Reader reader_;
    Timeline timeline_;
    Reactions reactions_;
    bool ready_=false,hinted_=false,reversing_=false;
    Clock quiet_until_=0;
    static const char* label(Route r){
        switch(r){
            case Route::web: return "YouTube Music";
            case Route::spotify: return "Spotify";
            case Route::local: return "local";
            default: return "inactive";
        }
    }
public:
    void reset(){timeline_.reset_playback();reactions_.cancel();reversing_=hinted_=false;quiet_until_=0;}
    void close(){reader_.close();ready_=false;reset();timeline_={};reactions_={};}
    bool reversing()const{return reversing_;}
    bool syncing()const{return reversing_ || (reactions_.pending() && GetTickCount64()<quiet_until_);}
    bool quiet()const{return reversing_ || GetTickCount64()<quiet_until_;}
    int take_line(bool safe){return reactions_.take(GetTickCount64(),safe);}
    const char* tick(fm::RadioEngine& engine,int feed,bool cabin,fm::LogFn log){
        Clock now=GetTickCount64();
        Signal msg;
        if(!reader_.read(now,msg))return nullptr;
        if(!ready_){ready_=true;log("tenet: timing connected, same-song sync enabled");}
        // Snapshot the receipt before the media read so a concurrently
        // confirmed seek cannot be paired with an older state snapshot.
        const unsigned receipt=reactions_.receipt();
        if(!timeline_.due(msg,now) && !timeline_.pending_receipt(receipt))return nullptr;
        Reading reading;
        fm::SpotifyState media;
        const int st=engine.station_index();
        const int gen=engine.tenet_generation();
        const char* gate="ok";
        if(!cabin)gate="outside active car mix";
        else if(st<0 || !engine.tenet_active())gate="engine inactive";
        else if(!fm::game_audio_custom_heard(1200,feed))gate="no recent native audio";
        else if(engine.media_target(st)==1){
            if(engine.spotify_fallback())gate="direct route";
            else{
                media=fm::spotify_state();
                // The controller may publish while we are acquiring its state lock.
                now=GetTickCount64();
                if(!fm::tenet_media::ready(media,now))
                    gate=!media.found?"no player":!media.playing?"paused":!media.tenet_session?"no eligible session":
                        !media.len_s?"no timeline":"stale or missing position";
                else{
                    const int position=int(std::lround(media.pos_s*1000)) + int(now-media.tenet_sample_ms);
                    if(position<int(media.len_s*1000))
                        reading={{media.tenet_web?Route::web:Route::spotify,feed,st,gen,media.song_id,media.tenet_session},position};
                    else gate="song ending";
                }
            }
        }else if(engine.tenet_local(st)){
            unsigned seq=0; int at=0;
            if(engine.tenet_cursor(seq,at))reading={{Route::local,feed,st,gen,seq,0},at};
            else gate="no local cursor";
        }else gate="unsupported source";
        if(timeline_.join_confirmed(receipt,msg,now,reading))
            log("tenet: #%u retained %llu ms confirmed history",receipt,(unsigned long long)timeline_.available());
        const auto history=timeline_.available();
        const auto d=timeline_.tick(msg,now,reading);
        const auto* source=label(reading.key.route);
        reversing_=msg.phase==1;
        if(d.action==Action::start){
            reactions_.cancel();
            log("tenet: #%u start, %s, %s, gate %s, %llu ms history, position %d ms",
                msg.serial,source,d.why,gate,(unsigned long long)history,reading.position);
        }else if(d.action==Action::seek){
            quiet_until_=now+8000;
            reactions_.begin(msg.serial,now,reading.key,d.target);
            const bool accepted=reading.key.route==Route::local ?
                engine.tenet_local_seek(st,gen,reading.key.song,d.target,now,msg.serial) :
                fm::spotify_tenet_seek(media,d.target,msg.serial);
            log("tenet: #%u %s, world back %u ms, target %d ms, %s",msg.serial,
                source,msg.back,d.target,accepted?"queued":"declined");
            if(!accepted){reactions_.cancel();return "Rewind: player unavailable";}
        }else if(d.action!=Action::quiet){
            reactions_.cancel();
            log("tenet: #%u world back %u ms, skipped (%s), gate %s",msg.serial,msg.back,d.why,gate);
            return "Rewind: music sync skipped";
        }else if(!reversing_){
            const auto outcome=reactions_.observe(now,reading,receipt);
            if(outcome==Reactions::Outcome::confirmed){
                quiet_until_=now+8000;
                log("tenet: #%u restore confirmed, position %d ms",msg.serial,reading.position);
                return "Rewind: song position restored";
            }
            if(outcome!=Reactions::Outcome::none){
                log("tenet: #%u restore unconfirmed (%s), gate %s",msg.serial,
                    outcome==Reactions::Outcome::timeout?"timeout":"player changed",gate);
                return "Rewind: position unconfirmed";
            }
            if(!hinted_ && reading.ok() && timeline_.available()>=15500){
                hinted_=true;
                log("tenet: %s ready with 15 seconds of continuous song history",source);
                return "Music ready for rewind";
            }
        }
        return nullptr;
    }
};
}
