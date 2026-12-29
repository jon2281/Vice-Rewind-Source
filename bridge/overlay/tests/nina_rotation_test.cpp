// Offline. Fabricate short, distinct signals, or pass a read-only, complete dj-r4
// directory as argv[1]. All files and state touched by the host live in scratch.
#include "windows_dj.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <set>

using namespace fm::dj;
namespace fs = std::filesystem;
#define REQUIRE(x) do{if(!(x))throw std::runtime_error("line "+std::to_string(__LINE__)+": " #x);}while(false)
static fs::path root,base,history,cursor_file;
static size_t mixed=0;
static bool scratch=false;
static std::string numbered(std::string stem,int id){
    char text[64];snprintf(text,sizeof(text),"%s-%03d.pcm",stem.c_str(),id);
    return text;
}
// Deliberately independent of the production mapping.
static fs::path path_of(int index,int bank) {
    std::string dir,stem;int id=0;
    if(index<14){dir="FennecLocal";stem="general";id=101+index;}
    else if(index<18){dir="FennecLocal";stem="news";id=41+index-14;}
    else if(index<23){constexpr int e[]={1,27,36,70,98};dir="NinaEvents";stem="event";id=e[index-18];}
    else if(index==23){dir="NinaEvents";stem="night";id=27;}
    else if(index<28){dir="NinaFavorites";stem="heart";id=index-23;}
    else {dir="NinaRewind";stem="rewind";id=index-27;}
    if(bank==0)dir="NinaEncore";
    if(bank==1)dir="NinaBonus";
    if(bank==2 && stem!="news" && stem!="night")stem="general";
    return base/dir/numbered(stem,id);
}
static void fixture(const fs::path& file,int code) {
    fs::create_directories(file.parent_path());
    std::vector<short> pcm(3000+size_t(code));
    for(size_t i=0;i<pcm.size();i++)pcm[i]=short((i&1?1:-1)*(1200+code*60));
    std::ofstream out(file,std::ios::binary);
    REQUIRE(out.write(reinterpret_cast<const char*>(pcm.data()),pcm.size()*2));
}
static void start(int voice,bool reset=true){
    if(reset && fs::exists(history))fs::remove(history);
    REQUIRE(host.start(base.wstring(),100,19));
    REQUIRE(host.voice(voice)==voice && host.studio_guest());
    REQUIRE(host.extra_lines()==14 && host.extra_returns()==4);
}
static int tag(int index,int bank) {
    if(index>=28)return 2201+index-28;
    if(bank!=2)return 0;
    return index==27?1:index==13?2:index==18?3:index==23?4:0;
}
static void play_file(const fs::path& file,int code,int expected_tag=0,bool interrupt=false) {
    std::vector<short> pcm(fs::file_size(file)/2);
    std::ifstream input(file,std::ios::binary);
    REQUIRE(input.read(reinterpret_cast<char*>(pcm.data()),pcm.size()*2));
    const auto until=GetTickCount64()+5000;
    while(!host.begin_block()){
        REQUIRE(!host.error() && host.busy() && GetTickCount64()<until);
        Sleep(1);
    }
    REQUIRE(host.started_take()==code && host.started_take()==0);
    REQUIRE(host.started_clip()==expected_tag && host.started_clip()==0);
    float amount=0;
    bool complete=false;
    constexpr size_t abortAt=1200;
    for(size_t i=0;i<pcm.size();++i){
        if(i%512==0)REQUIRE(host.begin_block());
        const bool abort=interrupt && i>=abortAt;
        if(i==abortAt && interrupt)host.silence();
        const float gain=.71f;
        float frame[]={.17f,-.19f};
        const bool more=host.mix(frame,gain);
        amount=abort ? std::max(0.f,amount-1.f/1200) :
                    std::min({1.f,amount+1.f/4320,float(pcm.size()-i-1)/12000.f});
        const float voice=pcm[i]*(1.f/32768)*gain*std::min(1.f,amount*5.f);
        REQUIRE(std::abs(frame[0]-(.17f*(1.f-.78f*amount)+voice))<.000001f);
        REQUIRE(std::abs(frame[1]-(-.19f*(1.f-.78f*amount)+voice))<.000001f);
        ++mixed;
        if(!more){
            REQUIRE(i+1==pcm.size() || (abort && amount==0.f));
            complete=true;
            break;
        }
    }
    REQUIRE(complete && !host.busy() && !host.error());
    REQUIRE(host.finished_clip()==(interrupt?-expected_tag:expected_tag));
    REQUIRE(host.finished_take()==(interrupt?-code:code));
}
static void play(int slot,int bank,bool interrupt=false) {
    play_file(path_of(slot,bank),slot*3+bank+1,tag(slot,bank),interrupt);
}
static void pass(int voice,int bank){
    start(voice);
    std::set<int> seen;
    for(int n=0;n<126 && seen.size()<14;++n){
        const auto id=host.speak(false,voice);
        REQUIRE(id>0);
        if(id>=(voice?301:101)){
            const int i=id-(voice?301:101);
            REQUIRE(i<14 && seen.insert(i).second);play(i,bank);
        }else play_file((voice?base/(voice==1?"male":"female"):root/"dj")/numbered("general",id),0);
    }
    REQUIRE(seen.size()==14);
    for(int n=0;n<46 && seen.size()<18;++n){
        const int id=-host.speak(true,voice);
        REQUIRE(id>0);
        if(id>=(voice?101:41)){
            const int i=id-(voice?101:41)+14;
            REQUIRE(i<18 && seen.insert(i).second);play(i,bank);
        }else play_file((voice?base/(voice==1?"male":"female"):root/"dj")/numbered("news",id),0);
    }
    REQUIRE(seen.size()==18);
    for(int i:{27,24,25,26}){
        REQUIRE(host.speak(false,voice,0,true,false,true));
        play(i,bank);seen.insert(i);
    }
    for(int i:{18,23,20,21,22,19}){
        // Reset only the older deck's intentional 18-event suppression.
        host.close();start(voice);
        const int native[]={1,27,36,70,98,27};
        const int studio[]={73,27,79,80,45,27};
        int id=(voice && voice!=3?studio:native)[i-18];
        REQUIRE(host.speak(false,voice,id,true,true)==id);
        play(i,bank);seen.insert(i);
    }
    for(int i=28;i<32;++i){
        REQUIRE(host.rewind_line(i-27) && !host.rewind_line(i-27));
        play(i,bank);seen.insert(i);
    }
    host.close();
    REQUIRE(seen.size()==32 && fs::file_size(cursor_file)==44);
    std::cout<<"32 exact routes and PCM mixes with host "<<voice<<", bank "<<bank<<"\n";
}
static void run(const fs::path& source){
    root=fs::current_path()/("nina-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    REQUIRE(fs::create_directory(root));scratch=true;
    base=root/"dj-r4";
    history=base/"vice-air-rotation-v1.bin";cursor_file=base/"vice-air-nina-rotation-v1.bin";
    for(int i=0;i<32;++i)for(int b=0;b<3;++b){
        auto file=path_of(i,b);
        REQUIRE(fs::path(nina::path(base.wstring(),i,b))==file);
        if(source.empty())fixture(file,i*3+b+1);
        else{
            fs::create_directories(file.parent_path());
            REQUIRE(fs::copy_file(source/file.lexically_relative(base),file));
        }
    }
    for(auto dir:{root/"dj",base/"male",base/"female"}){
        for(int n=1;n<=100;++n)fixture(dir/numbered("general",n),0);
        for(int n=1;n<=40;++n)fixture(dir/numbered("news",n),0);
    }
    pass(0,0);
    fs::rename(root/"dj",root/"hidden");
    pass(1,1);
    pass(2,2);
    fs::rename(root/"hidden",root/"dj");
    pass(0,0);
    fs::rename(root/"dj",root/"hidden");
    pass(3,1);pass(3,2);pass(3,0);
    fs::rename(root/"hidden",root/"dj");
    {
        fm::dj::Schedule q;
        for(int i=0;i<20;++i)REQUIRE(!q.welcome(true,2,"first",.25,true,30));
        REQUIRE(!q.welcome(true,2,"first",.25,false,30));
        for(int i=0;i<31;++i)REQUIRE(!q.welcome(true,2,"first",.25,true,30));
        REQUIRE(q.welcome(true,2,"first",.25,true,30));
        REQUIRE(q.cooldown==30);
        q.leave();q.cooldown=0;
        for(int i=0;i<50;++i)REQUIRE(!q.welcome(true,2,"second",.25,true,30));
    }
    // The forced After Dark ticket must always play originals, without advancing the guest bank.
    std::ofstream(base/"NinaAfterDark.once",std::ios::binary)<<"NINA4-V1";
    start(0);
    int t=0;
    for(int i:{27,13,18,23}){
        REQUIRE(host.preview() && !host.preview());
        play_file(path_of(i,2),0,++t);
    }
    REQUIRE(!host.preview_pending());
    REQUIRE(host.speak(false,0,0,true,false,true));play(27,1);
    REQUIRE(host.rewind_line(1));play(28,1,true);
    host.close();start(0);
    REQUIRE(host.rewind_line(1));play(28,1);
    REQUIRE(host.rewind_line(1));play(28,2);
    REQUIRE(host.rewind_line(1));play(28,0);
    host.close();
    // When one take is missing or damaged, skip it, visiting the remaining banks fairly.
    fs::remove(path_of(28,1));
    start(0);
    REQUIRE(host.rewind_line(1));play(28,2);
    REQUIRE(host.rewind_line(1));play(28,0);
    REQUIRE(host.rewind_line(1));play(28,2);
    std::ofstream(path_of(28,0),std::ios::binary)<<"truncated";
    REQUIRE(host.rewind_line(1));play(28,2);
    fs::remove(path_of(28,2));
    REQUIRE(host.rewind_line(1));
    const auto until=GetTickCount64()+3000;
    while(host.busy()){REQUIRE(GetTickCount64()<until);Sleep(1);}
    REQUIRE(host.error()==2201 && !host.started_take() && !host.finished_take());
    host.close();
    // Corruption resets this small file without touching the station decks.
    std::ofstream(cursor_file,std::ios::binary)<<"damaged";
    fs::remove(path_of(0,2));
    fs::remove(path_of(23,2));
    fs::remove(path_of(27,2));
    start(1);
    REQUIRE(host.rewind_line(2));play(29,0);
    REQUIRE(host.speak(false,1,27,true,true)==27);play(23,0);
    REQUIRE(host.speak(false,1,0,true,false,true));play(27,0);
    host.close();
    for(int i:{0,23,27})fixture(path_of(i,2),i*3+3);
    fs::rename(base/"NinaEncore",root/"encore");fs::rename(base/"NinaBonus",root/"bonus");
    fs::remove(cursor_file);
    start(2);
    REQUIRE(host.rewind_line(2));play(29,2);
    REQUIRE(host.rewind_line(2));play(29,2);
    host.close();REQUIRE(!fs::exists(cursor_file));
    std::cout<<"PASS persisted wrap, forced audition, interruption, gaps, legacy fallback, invalid history. Checked "<<mixed<<" stereo frames.\n";
}
int wmain(int argc,wchar_t** argv){
    int rc=0;
    try{run(argc>1?fs::path(argv[1]):fs::path());}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';rc=1;}
    host.close();
    if(scratch && root.parent_path()==fs::current_path() && root.filename().wstring().starts_with(L"nina-test-"))
        fs::remove_all(root);
    return rc;
}
