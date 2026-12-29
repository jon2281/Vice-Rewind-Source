// Exercise the production WIC reader and the wheel's bind/restore logic
// with synthetic 24-bit BMPs. Never opens a real player or graphics device.
#include "../src/logo_off.cpp"
#include <cassert>
#include <iostream>
#include <thread>
using Bytes=std::shared_ptr<const std::vector<uint8_t>>;
using Image=std::shared_ptr<const fm::CoverImage>;
static Bytes bitmap(int tint){
    std::vector<uint8_t> b(54+24,0);
    b[0]='B';b[1]='M';b[2]=uint8_t(b.size());b[10]=54;b[14]=40;
    b[18]=4;b[22]=2;b[26]=1;b[28]=24;b[34]=24;
    for(size_t i=54;i<b.size();i+=3){b[i]=17;b[i+1]=96;b[i+2]=uint8_t(tint);}
    return std::make_shared<const std::vector<uint8_t>>(std::move(b));
}
struct Target{unsigned changes=0,binds=0,releases=0;uint8_t tint=0;uint64_t pinned=0;bool fail=false;};
int main(){
    using namespace fm;
    CoverArt worker;
    worker.start(nullptr);
    auto read=[&](Bytes b){
        Image item;
        for(int i=0;i<200 && !item;i++){
            item=worker.tick("same-key",{},b);
            if(!item)Sleep(5);
        }
        assert(item && item->w==4 && item->h==2);
        return item;
    };
    auto a=bitmap(225),b=bitmap(150);
    auto img=read(a);
    assert(img->rgba[0]==225 && read(a)==img);
    // Rapid skips including bogus/missing art and a reused cache key.
    assert(!worker.tick("same-key",{},std::make_shared<const std::vector<uint8_t>>(32,1)));
    for(int i=0;i<50;i++)worker.tick("flicker",{},i%2?a:b);
    auto next=read(b);
    assert(next!=img && next->rgba[0]==150);
    worker.stop();
    Target t;
    g_started=g_ui_ok=g_custom=g_has_off=true;
    g_on.key=41;g_off.key=42;g_ui.ctx=&t;g_ui.size=sizeof g_ui;
    g_ui.picture_rgba=[](void* p,const char*,uint32_t w,uint32_t h,const uint8_t* px,size_t bytes,uint64_t* k){
        auto& t=*static_cast<Target*>(p);
        assert(bytes==16 && w==2 && h==2);
        if(t.fail)return VISE_ERR_OUT_OF_MEMORY;
        t.tint=px[0];++t.changes;*k=43;return VISE_OK;
    };
    g_ui.picture_bind=[](void* p,uint64_t asset,uint64_t picture){
        auto& t=*static_cast<Target*>(p);
        assert(asset==kCustomLogoAsset);++t.binds;t.pinned=picture;return VISE_OK;
    };
    g_ui.picture_release=[](void* p,uint64_t picture){
        auto& t=*static_cast<Target*>(p);
        assert(t.pinned!=picture);++t.releases;return VISE_OK;
    };
    logo_off_tick(1,false,{});assert(t.pinned==41);
    for(int i=0;i<100;i++)logo_off_tick(.3,false,img,false);
    assert(t.pinned==43 && t.changes==1 && t.binds==2 && t.tint==225);
    logo_off_tick(.3,false,next,true);
    assert(t.pinned==43 && t.changes==2 && t.tint==150);
    logo_off_tick(.3,false,{},true);assert(t.pinned==41);
    logo_off_tick(.3,true,next,true);assert(t.pinned==42);
    logo_off_tick(.3,false,next,true);assert(t.pinned==43 && t.changes==2);
    t.fail=true;logo_off_tick(.3,false,img,false);assert(t.pinned==41);
    t.fail=false;logo_off_tick(.3,false,next,true);assert(t.pinned==43);
    logo_off_stop();
    assert(t.releases==3 && t.pinned==0);
    std::cout<<"Custom wheel decode, late covers, cache collision, reuse, fallback, switch, release passed\n";
}
