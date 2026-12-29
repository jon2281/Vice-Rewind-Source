// Local story-mode test. Use the character-specific temperament natives only.
// IDs and signatures from ViceHook SDK + VISE natives, compared with VISE Menu.
// No raw score pointers, fixed tiers, fabricated condition or repeated write.
#include "main.h"
#include "natives.h"
#include "profile_support.h"
#include <cstddef>
#include <string>
#ifdef VICE_HAS_VISE_STATUS
#include <vise/game_ui.hpp>
#endif
namespace vice_recovery {
namespace {
bool ready=false, writeAllowed=false, hasSetter=false, quick=false;
Profile pressed{};
Verification check;
#ifdef VICE_HAS_VISE_STATUS
vise_gameui_api_v1 ui{};
#endif
}
void initialize(){
    ready=nativeExists(0x6BB683FC651CCE47ull) && nativeExists(0xDBC5FD94E329B1B7ull)
        && nativeExists(0x6FD083FFCF8D1155ull) && nativeExists(0x8E7E5529D775CC9Full);
    hasSetter=nativeExists(0x4FA3A918D3A62600ull)!=FALSE;
    HMODULE self=nullptr;
    wchar_t path[MAX_PATH]{};
    if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ready),&self)){
        const DWORD length=GetModuleFileNameW(self,path,MAX_PATH);
        if(length && length<MAX_PATH){
            const std::wstring file(path);
            const auto pos=file.find_last_of(L"\\/");
            if(pos!=std::wstring::npos){
                const std::wstring ini=file.substr(0,pos+1)+L"Rewind-settings.ini";
                writeAllowed=GetPrivateProfileIntW(L"Rewind",L"RestoreCriminalProfile",0,ini.c_str())==1;
                quick=GetPrivateProfileIntW(L"Rewind",L"QuickInjuryRewind",0,ini.c_str())==1;
            }
        }
    }
    logLine(quick ? "Rewind: quick hold enabled for free roam injury warnings" :
                    "Rewind: standard hold only");
    logLine(!ready ? "Rewind: profile readers unavailable" :
        writeAllowed && hasSetter ? "Rewind: experimental profile restore requested" : "Rewind: profile observe only");
}
static bool bindUI(){
#ifdef VICE_HAS_VISE_STATUS
    if(!ui.ctx){
        using GetUi=int(VISE_CALL*)(void*,uint32_t);
        const auto h=GetModuleHandleW(L"vise_core.dll");
        if(!h)return false;
        const auto get=reinterpret_cast<GetUi>(GetProcAddress(h,"vise_core_get_gameui_api"));
        vise_gameui_api_v1 a{};
        if(!get || !get(&a,sizeof(a)) || a.version!=VISE_GAMEUI_API_VERSION ||
           a.size<offsetof(vise_gameui_api_v1,mission_flag_get)+sizeof(a.mission_flag_get) ||
           !a.ctx || !a.mission_flag_get)return false;
        ui=a;
    }
    return true;
#else
    return false;
#endif
}
bool phoneOpen(){
#ifdef VICE_HAS_VISE_STATUS
    if(bindUI() && ui.size>=offsetof(vise_gameui_api_v1,phone_is_open)+sizeof(ui.phone_is_open) && ui.phone_is_open){
        int32_t on=0;
        return ui.phone_is_open(ui.ctx,&on)==VISE_OK && on!=0;
    }
#endif
    return false;
}
bool freeRoam(){
#ifdef VICE_HAS_VISE_STATUS
    if(!bindUI())return false;
    int32_t value=-1;
    if(ui.mission_flag_get(ui.ctx,&value)!=VISE_OK){ui={};return false;}
    return value==0;
#else
    return false;
#endif
}
Profile sample(){
    if(!ready || !freeRoam()) return {};
    const auto key=leadKey(static_cast<uint32_t>(PLAYER::VI_GET_PLAYER_CHARACTER_HASH(0)));
    if(!key)return {};
    const int k=static_cast<int>(key);
    return {key,PLAYER::_0xDBC5FD94E329B1B7(k),PLAYER::_0x6FD083FFCF8D1155(key),PLAYER::_0x8E7E5529D775CC9F(k)};
}
void begin(){check.reset();pressed=sample();}
void reset(){check.reset();pressed={};}
bool fastPress(){return quick && freeRoam();}
void release(Profile target,double sampleAge,double restoredClock){
    const Profile live=sample();
    const auto result=plan(target,pressed,live,sampleAge,writeAllowed && hasSetter);
    pressed={};
    switch(result){
        case Action::skip:logLine("Rewind: profile unavailable or protected");return;
        case Action::unchanged:logLine("Rewind: profile matches recorded state");return;
        case Action::conflict:logLine("Rewind: profile changed during hold, left alone");return;
        case Action::observe:logLine("Rewind: profile difference observed, no write");return;
        case Action::restore:break;
    }
    PLAYER::_0x4FA3A918D3A62600(target.key,target.value);
    check.begin(target,restoredClock);
    logLine("Rewind: profile requested, checking after one second");
}
void verify(double t){
    if(!check.pending || t<check.due)return;
    using R=Verification::Result;
    switch(check.check(t,sample())){
        case R::matched:logLine("Rewind: profile restored and read back");break;
        case R::different:logLine("Rewind: profile readback differs, no retry");break;
        case R::expired:logLine("Rewind: profile check unavailable");break;
        case R::none:break;
    }
}
} // namespace vice_recovery