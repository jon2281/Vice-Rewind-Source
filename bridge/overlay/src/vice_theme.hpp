#pragma once
#include <windows.h>
#include <string>

namespace vicephone {
// Private to the phone. Never let a theme change rewrite the radio settings.
struct Theme {
    bool loaded=false, sunset=false, bubble=true, transport=true;
    std::wstring path;
    void load(const std::wstring& folder){
        if(loaded || folder.empty())return;
        path=folder+L"\\vice-air-phone.ini";
        wchar_t name[32]{};
        GetPrivateProfileStringW(L"phone",L"theme",L"White",name,32,path.c_str());
        sunset=(_wcsicmp(name,L"Sunset")==0);
        bubble=GetPrivateProfileIntW(L"phone",L"now_playing_bubble",1,path.c_str())!=0;
        transport=GetPrivateProfileIntW(L"phone",L"home_buttons",1,path.c_str())!=0;
        loaded=true;
    }
    bool toggle(){
        sunset=!sunset;
        return loaded && WritePrivateProfileStringW(L"phone",L"theme",
            sunset?L"Sunset":L"White",path.c_str())!=FALSE;
    }
};
} // namespace vicephone
