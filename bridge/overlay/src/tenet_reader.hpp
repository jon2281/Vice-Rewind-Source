#pragma once
#include "tenet_timeline.hpp"
#include <windows.h>
#include <cstddef>
#include <cwchar>
namespace vice_tenet {
// The game loads both plugins. Tenet owns this process-specific mapping.
// No audio, user identifiers, addresses, or callbacks cross the boundary.
class Reader {
    struct Header {
        LONG revision;
        DWORD magic,phase,serial;
        ULONGLONG started,event;
        DWORD back,unused[7];
    };
    static_assert(sizeof(Header)==64 && offsetof(Header,started)==16 && offsetof(Header,back)==32);
    const volatile Header* view_=nullptr;
    Clock retry_=0;
public:
    bool attached()const {return view_!=nullptr;}
    void close(){
        if(view_) UnmapViewOfFile(const_cast<const Header*>(view_));
        view_=nullptr; retry_=0;
    }
    bool read(Clock now, Signal& result){
        if(!view_){
            if(now<retry_)return false;
            retry_=now+1000;
            wchar_t name[64];
            if(swprintf_s(name,L"Local\\ViceAirTenetV1_%lu",GetCurrentProcessId())<0)return false;
            HANDLE map=OpenFileMappingW(FILE_MAP_READ,FALSE,name);
            if(!map)return false;
            view_=static_cast<const volatile Header*>(MapViewOfFile(map,FILE_MAP_READ,0,0,sizeof(Header)));
            CloseHandle(map);
            if(!view_)return false;
        }
        // Never block a frame on a writer. An in-flight edge stays latched.
        LONG rev=view_->revision;
        if(rev&1)return false;
        MemoryBarrier();
        if(view_->magic!=0x31544156)return false;
        Signal copy{view_->phase,view_->serial,view_->started,view_->event,view_->back};
        MemoryBarrier();
        if(rev!=view_->revision || copy.phase>2 || !copy.serial || copy.event>now)return false;
        result=copy; return true;
    }
};
}
