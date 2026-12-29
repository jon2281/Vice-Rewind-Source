#pragma once
#include "vice_phone_draw.hpp"
#include "vice_home_resource.hpp"
#include "vice_home_frames.hpp"
#include <vise/game_ui.hpp>
#include <vector>
#include <string>
#include <cstdint>
#include <cstddef>

namespace vicebubble {
// One native UIImage and one private rotating picture alias. Keep a
// transparent texture registered when idle so a missing icon cannot appear.
// Never draw onto a screen, copy any wallpaper, change tiles or touch a label.
struct Strip {
    static constexpr size_t size=size_t(vicephone::stripWidth)*vicephone::stripHeight*4;
    enum class Result { ready, waiting, unavailable };
    uint64_t id=0,retry=0,nextTitle=0;
    vicehome::LiveFrames frames;
    bool routed=false;
    void configure(const vise_gameui_api_v1& a,vicehome::GetPrefix get){
        if(!id && supported(a) && !frames.attempted)
            frames.configure(a,vicehome::gameKey(get,a.ctx),vicehome::artName);
    }
    bool busy=false,visible=false,dark=false,prepared=false;
    std::string caption,hint;
    std::shared_ptr<const fm::CoverImage> art;
    std::vector<uint8_t> bytes;
    unsigned failures=0;
    static bool supported(const vise_gameui_api_v1& a){
        return a.ctx && a.size>=offsetof(vise_gameui_api_v1,picture_rgba)+sizeof a.picture_rgba &&
               a.picture_rgba && a.picture_release;
    }
    bool publish(const vise_gameui_api_v1& a,const uint8_t* p,uint64_t now){
        if(!supported(a) || now<retry || !p)return false;
        uint64_t key=0;
        using ResultCode=vicehome::LiveFrames::Result;
        switch(frames.show(a,p,vicephone::stripWidth,vicephone::stripHeight,size,now,key)){
        case ResultCode::ok:
            routed=true;id=key;retry=0;failures=0;return true;
        case ResultCode::busy:
            retry=now+35;return false;
        case ResultCode::error:
            ++failures;retry=now+125;return false;
        case ResultCode::direct:
            break;
        }
        auto status=a.picture_rgba(a.ctx,vicehome::artName,vicephone::stripWidth,
            vicephone::stripHeight,p,size,&key);
        if(status!=VISE_OK || !key || (!routed && id && id!=key)){
            ++failures;retry=now+(failures<5?125:1200);return false;
        }
        if(frames.alias)frames.release(a);
        routed=false;
        id=key;retry=0;failures=0;
        return true;
    }
    bool clear(const vise_gameui_api_v1& a,uint64_t now){
        if(!visible && id)return true;
        static constexpr uint8_t empty[size]{};
        if(!publish(a,empty,now))return false;
        visible=false;return true;
    }
    template<class Worker> void cancel(Worker& w){
        if(busy)w.discard();
        busy=prepared=false;bytes.clear();
    }
    template<class Worker> void suspend(const vise_gameui_api_v1& a,Worker& w,uint64_t now){
        cancel(w);caption.clear();hint.clear();art.reset();
        if(visible)clear(a,now);
    }
    template<class Worker> void stop(const vise_gameui_api_v1& a,Worker& w){
        cancel(w);
        if(id && !routed && supported(a))a.picture_release(a.ctx,id);
        frames.release(a);frames={};routed=false;
        id=retry=nextTitle=0;visible=false;art.reset();caption.clear();hint.clear();failures=0;
    }
    template<class Worker> Result compose(const vise_gameui_api_v1& a,Worker& w,
                                    const std::string& title,const char* key,bool sunset,uint64_t now,
                                    const std::shared_ptr<const fm::CoverImage>& cover={}){
        if(!supported(a) || !id || title.empty())return Result::unavailable;
        if(caption!=title || hint!=key || dark!=sunset || cover!=art){
            cancel(w);
            caption=title;hint=key;dark=sunset;art=cover;
        }
        if(prepared && visible)return Result::ready;
        if(now<retry || now<nextTitle)return Result::waiting;
        if(!busy && bytes.empty()){
            vicephone::View v;
            v.homeStrip=v.playing=true;v.title=caption;v.sunset=dark;v.note=hint;v.cover=art;
            w.send(v);busy=true;
        }
        if(busy){
            if(!w.take(bytes)){cancel(w);retry=now+750;return Result::unavailable;}
            if(bytes.empty())return Result::waiting;
            busy=false;
        }
        if(bytes.size()!=size){cancel(w);retry=now+600;return Result::unavailable;}
        if(!publish(a,bytes.data(),now))return Result::waiting;
        bytes.clear();
        // A skip storm must not turn into a texture upload per frame.
        nextTitle=now+(routed?160:270);prepared=visible=true;
        return Result::ready;
    }
};
} // namespace vicebubble
