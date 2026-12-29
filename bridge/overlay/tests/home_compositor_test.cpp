#include "vice_handset.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>
#include <vector>
using namespace vicephone;
using namespace std::chrono;
static void save_png(std::filesystem::path file,std::vector<unsigned char> v){
    for(size_t i=0;i<v.size();i+=4)std::swap(v[i],v[i+2]);
    Gdiplus::Bitmap bmp(stripWidth,stripHeight,stripWidth*4,PixelFormat32bppARGB,v.data());
    assert(bmp.GetLastStatus()==Gdiplus::Ok);
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    assert(bmp.Save(file.c_str(),&png)==Gdiplus::Ok);
}
int wmain(int argc,wchar_t** argv){
    using Buffer=std::vector<uint8_t>;
    HandsetArt artist;
    Buffer out,other;
    View row; row.homeStrip=true;row.playing=true;row.sunset=true;row.note="RS";
    assert(!artist.raster(row,out));
    row.title="Ocean After Dark";
    assert(artist.raster(row,out));
    constexpr size_t s=size_t(stripHeight)*stripWidth*4;
    assert(out.size()==s && out[3]==0 && out[s-1]==0 && out[s/2+4*400+3]>220);
    if(argc==2)save_png(std::filesystem::path(argv[1])/L"handset-dark.png",out);
    // Synthetic cover. Left/right bands on this wide picture should be
    // cropped out. The phone painter receives RGBA, including a late image.
    {
        const int pitch=180;
        auto art=std::make_shared<fm::CoverImage>();art->w=pitch;art->h=120;
        for(int y=0;y<120;y++)for(int x=0;x<pitch;x++){
            int u=x-30;
            unsigned c=0;
            if(u<0 || u>=120)c=0x00ff00;
            else{
                int r=48+y/3,g=24+y/2,b=102+y/2;
                c=(r<<16)|(g<<8)|b;
                if((u-60)*(u-60)+(y-56)*(y-56)<44*44 && (y<54 || y%10>1))
                    c=0xff2600+((180-2*y)<<8)+(45+y/2);
                if(y>73+std::sin(.08*u)*7 || y>78-std::cos(.11*u)*13)c=0x241337;
                if(y>87)c=((y+u/8)%7==0 && std::abs(u-59)<(y-64)/2)?0xff7282:0x173758;
                if(y>91 && (3*y+int(std::sin(.09*u)*4))%20==0)c=0x42cadd;
            }
            for(int k:{16,8,0})art->rgba.push_back(uint8_t(c>>k));
            art->rgba.push_back(255);
        }
        View mini=row;mini.note="buttons";mini.cover=art;
        for(bool sunset:{false,true}){
            mini.sunset=sunset;
            assert(artist.raster(mini,other));
            auto channel=[&](size_t x,size_t y,int c){return other[(y*stripWidth+x)*4+c];};
            assert(channel(40,25,0)>240 && channel(40,25,2)<110);
            for(size_t y=11;y<63;y++)for(size_t x=13;x<66;x++)
                assert(!(channel(x,y,1)>235 && channel(x,y,0)<30 && channel(x,y,2)<30));
            if(argc==2)save_png(std::filesystem::path(argv[1])/(sunset?L"album-dark.png":L"album-light.png"),other);
        }
        const auto painted=other;
        mini.cover.reset();
        assert(artist.raster(mini,other) && other!=painted);
        auto mark=other;
        for(size_t i=0;i<s;i++)if((i/4)%stripWidth>=75)assert(mark[i]==painted[i]);
        auto bad=std::make_shared<fm::CoverImage>();bad->w=INT_MAX;bad->h=0;
        mini.cover=bad;assert(artist.raster(mini,other) && other==mark);
        bad->w=60;bad->h=60;bad->rgba.resize(6);
        assert(artist.raster(mini,other) && other==mark);
        mini.cover=art;mini.title="When the Last Train Pulls Away From the Station";
        assert(artist.raster(mini,other));
        // A long title must not be able to paint in the button area.
        for(size_t i=0;i<s;i++)if((i/4)%stripWidth>=529)assert(other[i]==painted[i]);
        if(argc==2)save_png(std::filesystem::path(argv[1])/L"album-long.png",other);
        mini.title="Ocean After Dark";mini.cover.reset();
        if(argc==2)save_png(std::filesystem::path(argv[1])/L"album-none.png",mark);
        mini.cover=art;mini.note="idle";assert(artist.raster(mini,other));auto empty=other;
        mini.cover.reset();assert(artist.raster(mini,other) && other==empty);
        mini.cover=art;mini.note="RS";
        assert(artist.raster(mini,other) && other!=out);
        std::puts("PASS album thumbnail, crop, RGBA order, idle, malformed inputs, both themes and title bounds");
    }
    auto t=steady_clock::now();
    for(int i=0;i<35;++i){
        View changed=row;changed.title=i%2?"Another very long song with a lot of words, and just one more":"Açaí  東京  ✦";
        changed.note=i%2?"K":"R3";changed.sunset=i%2;
        assert(artist.raster(changed,other) && other.size()==s && other!=out);
        if(i==0 && argc==2)save_png(std::filesystem::path(argv[1])/L"handset-white.png",other);
        if(i==1 && argc==2)save_png(std::filesystem::path(argv[1])/L"handset-long.png",other);
    }
    std::printf("35 offline phone strips averaged %.2f ms each on one background worker\n",
                duration<double,std::milli>(steady_clock::now()-t).count()/35);
    Compositor worker;
    auto take=[&](size_t size){
        other.clear();const auto end=steady_clock::now()+seconds(7);
        while(steady_clock::now()<end){
            assert(worker.take(other));
            if(!other.empty())break;
            std::this_thread::sleep_for(milliseconds(3));
        }
        assert(other.size()==size);
    };
    worker.send(row);take(s);assert(out==other);
    View app;app.title="Full player";app.artist="A demo artist";app.playing=true;app.sunset=true;
    for(int i=0;i<7;++i){
        worker.send(app);worker.send(row);worker.discard();worker.send(app);
        take(690*1206*4);
        worker.send(app);worker.discard();
        auto burst=row;
        for(int j=0;j<40;++j){burst.title=std::to_string(j);worker.send(burst);}
        worker.send(row);take(s);assert(other==out);
    }
    worker.stop();
    std::puts("PASS real handset raster, title clipping, both themes and full-page / strip handoff under bursts");
}
