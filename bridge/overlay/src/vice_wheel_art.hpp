// One named texture for the Custom wheel entry. Images have already been
// decoded by CoverArt. No files or player/network requests from the UI thread.
#pragma once
#include "cover_art.hpp"
#include <vise/game_ui.hpp>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <vector>
namespace fm {
struct WheelCover {
    using Image=std::shared_ptr<const CoverImage>;
    Image displayed,failed;
    uint64_t key=0;
    int tries=0;
    Image retry;
    // Only the active Custom source can change the artwork. Keep existing
    // station and off logos available on every failure, including out of slots.
    uint64_t prepare(const vise_gameui_api_v1& api,const Image& current) {
        if(!current || !api.ctx || api.size<offsetof(vise_gameui_api_v1,picture_rgba)+sizeof api.picture_rgba ||
           !api.picture_rgba || !api.picture_release)return 0;
        if(current==displayed)return key;
        if(current==failed)return 0;
        if(current!=retry){retry=current;tries=0;}
        const int w=current->w,h=current->h,n=std::min(w,h);
        if(n<1||w>512||h>512||current->rgba.size()!=size_t(w)*h*4)return 0;
        const auto* pixels=current->rgba.data();
        std::vector<uint8_t> crop;
        if(w!=h){
            crop.resize(size_t(n)*n*4);
            for(int y=0;y<n;++y)
                std::memcpy(crop.data()+size_t(y)*n*4,pixels+((y+(h-n)/2)*w+(w-n)/2)*4,n*4);
            pixels=crop.data();
        }
        uint64_t out=0;
        auto st=api.picture_rgba(api.ctx,"vice_air_custom_now_01",n,n,pixels,size_t(n)*n*4,&out);
        if(st!=VISE_OK || !out){
            if(st!=VISE_ERR_UNAVAILABLE || ++tries>=4)failed=current;
            return 0;
        }
        key=out;displayed=current;failed.reset();retry.reset();tries=0;
        return key;
    }
    void release(const vise_gameui_api_v1& api){
        if(key && api.picture_release)api.picture_release(api.ctx,key);
        *this={};
    }
};
// Some Windows players announce a title before they publish their picture.
// Poll only for missing covers. An optional second check catches the old
// thumbnail briefly published under a new title. Limit all retries per song.
struct ArtWindow {
    uint64_t next=0;
    unsigned i=0;
    bool due(uint64_t now,bool changed,bool enabled){
        if(changed){i=0;next=0;return true;}
        return enabled && next && now>=next;
    }
    void sampled(uint64_t now,bool found,bool web=false){
        constexpr uint64_t delays[]={650,1550,3500,7000};
        // RadioWeb may publish a provisional thumbnail at ~650 ms and
        // replace it a second later. Check once more for that final picture.
        next=(i>=4 || (found && i>=(web?2u:1u)))?0:now+delays[i];
        if(i<4)++i;
    }
};
} // namespace fm
