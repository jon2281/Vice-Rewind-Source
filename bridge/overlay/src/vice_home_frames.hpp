#pragma once
#include <vise/game_ui.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vicehome {
// VISE 1.1 appends picture_key() to the older v1 table. Read only that
// versioned prefix, and verify both the context and the returned length.
// See qa/live_key_abi.cpp, compiled against the actual 1.1 header.
using KeyFor = uint64_t(VISE_CALL*)(void*,const char*);
using GetPrefix = int(VISE_CALL*)(void*,uint32_t);
inline constexpr size_t keyOffset=offsetof(vise_gameui_api_v1,phone_overlay_set)+8*sizeof(void*);
static_assert(sizeof(void*)==8 && keyOffset==704);
inline KeyFor gameKey(GetPrefix read,void* owner){
    if(!read || !owner)return nullptr;
    constexpr uint32_t want=uint32_t(keyOffset+sizeof(KeyFor));
    alignas(void*) unsigned char buf[want]{};
    if(!read(buf,want))return nullptr;
    uint32_t size=0,version=0;
    void* ctx=nullptr;
    std::memcpy(&size,buf+offsetof(vise_gameui_api_v1,size),sizeof size);
    std::memcpy(&version,buf+offsetof(vise_gameui_api_v1,version),sizeof version);
    std::memcpy(&ctx,buf+offsetof(vise_gameui_api_v1,ctx),sizeof ctx);
    if(size<want || version!=VISE_GAMEUI_API_VERSION || ctx!=owner)return nullptr;
    KeyFor fn=nullptr;
    std::memcpy(&fn,buf+keyOffset,sizeof fn);
    return fn;
}

// The layout refers to one private asset name. In VISE, a loaded picture
// takes precedence over an alias of the same name. Never register pixels
// directly under that name while using aliases. Publish a complete frame
// to a DIFFERENT resource first, then repoint the private asset in one call.
struct LiveFrames {
    static constexpr const char* names[]={"vice_air_strip_538_a","vice_air_strip_538_b","vice_air_strip_538_c"};
    struct Page { uint64_t expected=0,owned=0,retired=0; };
    std::array<Page,3> pages{};
    uint64_t alias=0;
    int active=-1;
    uint64_t serial=0;
    unsigned errors=0;
    int lastStatus=0;
    bool bound=false, fallback=false, attempted=false;
    static constexpr uint64_t coolMs=550;
    enum class Result { ok, busy, error, direct };
    bool configure(const vise_gameui_api_v1& ui,KeyFor key,const char* asset){
        if(attempted)return alias!=0;
        attempted=true;
        if(!key || !ui.ctx || !ui.picture_bind || !ui.picture_rgba || !ui.picture_release)return false;
        const auto a=key(ui.ctx,asset);
        if(!a)return false;
        for(size_t i=0;i<pages.size();i++){
            const auto id=key(ui.ctx,names[i]);
            if(!id || id==a)return false;
            for(size_t j=0;j<i;j++)if(id==pages[j].expected)return false;
            pages[i].expected=id;
        }
        alias=a;
        return true;
    }
    int available(uint64_t now)const{
        for(int n=1;n<=3;n++){
            int i=(active+n)%3;
            const auto& page=pages[i];
            if(i!=active && (!page.retired || (now>=page.retired && now-page.retired>=coolMs)))return i;
        }
        return -1;
    }
    void release(const vise_gameui_api_v1& ui){
        if(bound && ui.picture_bind && ui.ctx)ui.picture_bind(ui.ctx,alias,0);
        bound=false;
        if(ui.ctx && ui.picture_release)for(auto& page:pages){
            if(page.owned)ui.picture_release(ui.ctx,page.owned);
            page={};
        }
        alias=0;
        active=-1;
    }
    Result failed(const vise_gameui_api_v1& ui,int status){
        // Do not retire the last successfully bound picture before its replacement exists.
        lastStatus=status;
        ++errors;
        // Do not disturb the currently bound frame on transient failures.
        if(status==VISE_ERR_UNAVAILABLE && errors<3)return Result::error;
        // Recover a slot if the picture table is full. The active page
        // stays bound until the direct fallback has been published.
        for(int i=0;i<3;++i){
            auto& page=pages[i];
            if(i==active || !page.owned)continue;
            if(ui.picture_release(ui.ctx,page.owned)==VISE_OK)page.owned=0;
        }
        fallback=true;
        return Result::direct;
    }
    Result show(const vise_gameui_api_v1& ui,const uint8_t* rgba,uint32_t width,uint32_t height,
                size_t len,uint64_t now,uint64_t& key){
        if(!alias || fallback)return Result::direct;
        const int next=available(now);
        if(next<0)return Result::busy;
        auto& page=pages[next];
        uint64_t uploaded=0;
        const auto st=ui.picture_rgba(ui.ctx,names[next],width,height,rgba,len,&uploaded);
        if(st!=VISE_OK)return failed(ui,int(st));
        if(!uploaded || uploaded!=page.expected)return failed(ui,VISE_ERR_INVALID_ARG);
        page.owned=uploaded;
        const auto b=ui.picture_bind(ui.ctx,alias,uploaded);
        if(b!=VISE_OK)return failed(ui,int(b));
        if(active>=0)pages[active].retired=now;
        active=next;
        bound=true;
        errors=0;
        lastStatus=0;
        key=uploaded;
        ++serial;
        return Result::ok;
    }
};
} // namespace vicehome
