// Local preview, opt-in at startup. Only the desktop shortcut's isolated Chrome
// profile is eligible. Never fall back to an arbitrary browser, tab, or endpoint.
#pragma once
#include <windows.h>
#include <atomic>
#include <tlhelp32.h>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace fm::radio_web {
struct Binding { DWORD pid; std::uint64_t created; };
inline std::atomic<Binding> bound{Binding{}};
inline std::atomic<bool> prefer{false};
inline std::atomic<uint64_t> phone_scan_until{0},phone_sessions{0};
inline bool same_binding(Binding a,Binding b) {return a.pid==b.pid && a.created==b.created;}
inline constexpr auto session_id=L"Chrome.music.youtube.com_/.MusicProfile.Default";
inline bool enabled() {return bound.load().pid!=0;}
inline bool session(const std::wstring& id) {return !_wcsicmp(id.c_str(),session_id);}
inline bool identity(HANDLE h, std::uint64_t& birth) {
    FILETIME t{},e{},k{},u{};
    if(!h || !GetProcessTimes(h,&t,&e,&k,&u))return false;
    birth=(std::uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;
    wchar_t path[MAX_PATH]={}, program[MAX_PATH]={}; DWORD n=MAX_PATH;
    const auto len=GetEnvironmentVariableW(L"ProgramFiles",program,MAX_PATH);
    if(!len || len>=MAX_PATH || !QueryFullProcessImageNameW(h,0,path,&n))return false;
    const auto expected=std::wstring(program)+L"\\Google\\Chrome\\Application\\chrome.exe";
    return !_wcsicmp(path,expected.c_str());
}
inline bool valid(Binding b) {
    if(!b.pid || !b.created)return false;
    HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,b.pid);
    if(!h)return false;
    std::uint64_t t=0;
    const bool ok = WaitForSingleObject(h,0)==WAIT_TIMEOUT && identity(h,t) && t==b.created;
    CloseHandle(h);
    return ok;
}
inline Binding from_shortcut() {
    wchar_t path[MAX_PATH]={};
    const auto n=GetEnvironmentVariableW(L"LOCALAPPDATA",path,MAX_PATH);
    if(!n || n>=MAX_PATH)return {};
    FILE* fp=nullptr;
    const auto file=std::wstring(path)+L"\\RadioWeb\\window.txt";
    if(_wfopen_s(&fp,file.c_str(),L"rt")||!fp)return {};
    Binding b{};
    const int count=fscanf_s(fp,"%lu %llu",&b.pid,&b.created);
    fclose(fp);
    return count==2 && valid(b) ? b : Binding{};
}
inline Binding resolve(bool web) {
    if(!web)return {};
    const auto player=from_shortcut();
    // A closed window cannot authorize taking over another media session.
    return player.pid ? player : Binding{0xffffffffu,0};
}
inline bool owns(DWORD pid, Binding binding=radio_web::bound.load()) {
    if(!pid || !valid(binding))return false;
    if(pid==binding.pid)return true;
    HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
    if(!proc)return false;
    std::uint64_t t=0;
    const bool ok=WaitForSingleObject(proc,0)==WAIT_TIMEOUT && identity(proc,t) && t>=binding.created;
    CloseHandle(proc);
    if(!ok)return false;
    struct Cache {Binding parent, audio;};
    static thread_local Cache last{};
    if(last.parent.pid==binding.pid && last.parent.created==binding.created &&
        last.audio.pid==pid && last.audio.created==t)return true;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE)return false;
    PROCESSENTRY32W p{sizeof(p)};
    bool child=false;
    for(BOOL more=Process32FirstW(snapshot,&p); more; more=Process32NextW(snapshot,&p)) {
        if(p.th32ProcessID==pid){child=p.th32ParentProcessID==binding.pid;break;}
    }
    CloseHandle(snapshot);
    if(child)last={binding,{pid,t}};
    return child;
}
} // namespace fm::radio_web
