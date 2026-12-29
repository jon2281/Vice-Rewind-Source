#include "scene_boundary.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace vice_rewind;
int main(){
    Gate g;
    auto f=Mission::free,m=Mission::active,u=Mission::unknown;
    assert(g.poll(2,false,f,false)==Reason::clear);
    assert(g.poll(4,false,m,false)==Reason::disabled);
    assert(g.poll(55,true,m,true)==Reason::cutscene);
    assert(g.poll(60,false,m,true)==Reason::transition);
    assert(g.poll(454,false,m,true)==Reason::clear);
    assert(g.poll(460,false,m,false)==Reason::disabled);
    assert(g.poll(461,false,m,true)==Reason::clear);
    assert(g.poll(462,false,u,false)==Reason::unsupported);
    assert(g.poll(463,false,u,true)==Reason::clear);
    assert(g.poll(470,false,f,false)==Reason::transition);
    assert(g.poll(920,false,f,false)==Reason::clear);
    for(auto flag:{false,true})for(auto mode:{f,m,u})assert(g.poll(999,true,mode,flag)==Reason::cutscene);
    Signal sig;
    assert(sig.start());
    auto name=std::wstring(L"Local\\ViceAirSceneV1-")+std::to_wstring(GetCurrentProcessId());
    HANDLE read=OpenEventW(SYNCHRONIZE,FALSE,name.c_str());assert(read);
    assert(WaitForSingleObject(read,0)==WAIT_OBJECT_0);
    for(auto reason:{Reason::clear,Reason::disabled,Reason::cutscene,Reason::transition,Reason::unsupported,Reason::clear}){
        assert(sig.apply(reason));
        assert(WaitForSingleObject(read,0)==(reason==Reason::clear?WAIT_TIMEOUT:WAIT_OBJECT_0));
    }
    CloseHandle(read);sig.close();
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/(L"tenet-switch-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    assert(fs::create_directory(dir));
    load_options(dir.wstring());assert(mission_rewinds());
    for(auto on:{false,true}){
        assert(save_mission_rewinds(on));allowed=!on;
        load_options(dir.wstring());assert(mission_rewinds()==on);
    }
    DWORD att=GetFileAttributesW(settings_file.c_str());
    assert(SetFileAttributesW(settings_file.c_str(),att|FILE_ATTRIBUTE_READONLY));
    assert(!save_mission_rewinds(false)&&mission_rewinds());
    assert(SetFileAttributesW(settings_file.c_str(),att));
    fs::remove(settings_file);fs::remove(dir);
    std::cout<<"Mission boundaries, on/off, settings persistence and named scene event passed\n";
}