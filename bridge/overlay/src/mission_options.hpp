#pragma once
#include <windows.h>
#include <string>
#include <atomic>
#include <mutex>

namespace vice_rewind {
// Shared by the script and UI in one module, separate from radio.ini.
inline std::mutex settings_lock;
inline std::wstring settings_file;
inline std::atomic<bool> keyboard{true};
inline std::atomic<bool> allowed{true};
inline bool mission_rewinds() noexcept {return allowed.load();}
inline void load_options(const std::wstring& plugin_dir) {
    std::lock_guard<std::mutex> hold(settings_lock);
    settings_file=plugin_dir+L"\\Rewind-settings.ini";
    const int saved=GetPrivateProfileIntW(L"Rewind",L"AllowMissionRewinds",1,settings_file.c_str());
    allowed.store(saved==1);
}
inline bool save_mission_rewinds(bool enable) {
    std::lock_guard<std::mutex> hold(settings_lock);
    if(settings_file.empty())return false;
    const auto attr=GetFileAttributesW(settings_file.c_str());
    if(attr!=INVALID_FILE_ATTRIBUTES && (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY)))return false;
    if(!WritePrivateProfileStringW(L"Rewind",L"AllowMissionRewinds",enable?L"1":L"0",settings_file.c_str()))return false;
    allowed.store(enable);
    return true;
}
}