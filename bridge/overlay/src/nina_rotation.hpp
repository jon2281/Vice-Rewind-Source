// Three interchangeable recordings for each of 32 Nina cues. Script/mixer
// threads pass small numeric tags only. All PCM reads stay on the voice worker.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <windows.h>

namespace fm::dj::nina {
enum : int { General=0, News=14, Event=18, Night=23, Heart=24, Rewind=28, Count=32 };
enum : int { Encore=0, Bonus=1, Original=2 };
struct Cue { const char* id; const wchar_t* original; };
inline constexpr Cue cues[]={
    {"general-101", L"\\FennecLocal\\general-101.pcm"},
    {"general-102", L"\\FennecLocal\\general-102.pcm"},
    {"general-103", L"\\FennecLocal\\general-103.pcm"},
    {"general-104", L"\\FennecLocal\\general-104.pcm"},
    {"general-105", L"\\FennecLocal\\general-105.pcm"},
    {"general-106", L"\\FennecLocal\\general-106.pcm"},
    {"general-107", L"\\FennecLocal\\general-107.pcm"},
    {"general-108", L"\\FennecLocal\\general-108.pcm"},
    {"general-109", L"\\FennecLocal\\general-109.pcm"},
    {"general-110", L"\\FennecLocal\\general-110.pcm"},
    {"general-111", L"\\FennecLocal\\general-111.pcm"},
    {"general-112", L"\\FennecLocal\\general-112.pcm"},
    {"general-113", L"\\FennecLocal\\general-113.pcm"},
    {"general-114", L"\\FennecLocal\\general-114.pcm"},
    {"news-041", L"\\FennecLocal\\news-041.pcm"},
    {"news-042", L"\\FennecLocal\\news-042.pcm"},
    {"news-043", L"\\FennecLocal\\news-043.pcm"},
    {"news-044", L"\\FennecLocal\\news-044.pcm"},
    {"event-001", L"\\NinaEvents\\general-001.pcm"},
    {"event-027", L"\\NinaEvents\\general-027.pcm"},
    {"event-036", L"\\NinaEvents\\general-036.pcm"},
    {"event-070", L"\\NinaEvents\\general-070.pcm"},
    {"event-098", L"\\NinaEvents\\general-098.pcm"},
    {"night-027", L"\\NinaEvents\\night-027.pcm"},
    {"heart-001", L"\\NinaFavorites\\general-001.pcm"},
    {"heart-002", L"\\NinaFavorites\\general-002.pcm"},
    {"heart-003", L"\\NinaFavorites\\general-003.pcm"},
    {"heart-004", L"\\NinaFavorites\\general-004.pcm"},
    {"rewind-001", L"\\NinaRewind\\general-001.pcm"},
    {"rewind-002", L"\\NinaRewind\\general-002.pcm"},
    {"rewind-003", L"\\NinaRewind\\general-003.pcm"},
    {"rewind-004", L"\\NinaRewind\\general-004.pcm"},
};
static_assert(std::size(cues)==Count);
inline constexpr const char* banks[]={"Encore","Bonus","Original"};
inline int event(int id) {
    switch(id){
        case 1:return Event;
        case 27:return Event+1;
        case 36:return Event+2;
        case 70:return Event+3;
        case 98:return Event+4;
        default:return -1;
    }
}
inline int guest(int id, int voice) {
    // Studio and Fennec share recordings even though the public deck numbers differ.
    if(voice){
        if(id>=301 && id<=314)return General+id-301;
        if(id<=-101 && id>=-104)return News+(-id-101);
    }else{
        if(id>=101 && id<=114)return General+id-101;
        if(id<=-41 && id>=-44)return News+(-id-41);
    }
    return -1;
}
inline std::wstring path(const std::wstring& dir,int slot,int bank) {
    if(bank==Original)return dir+cues[slot].original;
    const std::string_view id=cues[slot].id;
    return dir+(bank==Encore?L"\\NinaEncore\\":L"\\NinaBonus\\")+std::wstring(id.begin(),id.end())+L".pcm";
}
inline bool available(const std::wstring& dir,int slot) {
    for(int b:{Original,Encore,Bonus}){
        const DWORD a=GetFileAttributesW(path(dir,slot,b).c_str());
        if(a!=INVALID_FILE_ATTRIBUTES && !(a&FILE_ATTRIBUTE_DIRECTORY))return true;
    }
    return false;
}
inline constexpr int token(int slot,int bank){return 1+slot*3+bank;}
inline constexpr int slot_of(int token){return (token-1)/3;}
inline constexpr int bank_of(int token){return (token-1)%3;}

// Independent from the station's shuffle deck and from the Setup auditions.
// No artist, title, playback history, account or game state is stored.
class Order {
    struct Record {
        uint32_t version=0x31414E56u;
        std::array<uint8_t,Count> next{};
        uint8_t favorite=0,night=0;
        uint16_t reserved=0;
        uint32_t checksum=0;
        uint32_t sum() const {
            uint32_t s=version;
            for(const auto x:next)s=(s^x)*16777619u;
            return (s^favorite)*16777619u ^ night;
        }
    } data;
    static_assert(sizeof(Record)==44);
    std::wstring file;
    bool enabled=false;
public:
    void init(const std::wstring& dir){
        data={};file=dir+L"\\vice-air-nina-rotation-v1.bin";
        enabled=GetFileAttributesW((dir+L"\\NinaEncore").c_str())!=INVALID_FILE_ATTRIBUTES ||
                GetFileAttributesW((dir+L"\\NinaBonus").c_str())!=INVALID_FILE_ATTRIBUTES;
        if(!enabled)return;
        HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(h==INVALID_HANDLE_VALUE)return;
        Record in{}; DWORD bytes=0;
        const bool valid=GetFileSize(h,nullptr)==sizeof(in) && ReadFile(h,&in,sizeof(in),&bytes,nullptr) && bytes==sizeof(in);
        CloseHandle(h);
        if(!valid || in.version!=data.version || in.checksum!=in.sum() || in.favorite>4 ||
           in.night>1 || in.reserved)return;
        for(auto x:in.next)if(x>Original)return;
        data=in;
    }
    int previous_favorite()const{return data.favorite;}
    void sit_out(){data.favorite=0;}
    bool night_first()const{return data.night==0;}
    template<class Read> int choose(int slot,Read read)const{
        if(slot<0 || slot>=Count)return 0;
        for(int i=0;i<(enabled?3:1);++i){
            const int bank=enabled?(data.next[slot]+i)%3:Original;
            if(read(bank))return token(slot,bank);
        }
        return 0;
    }
    // Called only for a finished mix. Start the next search after the actual
    // take, so absent or damaged optional files do not cause repeat loops.
    void commit(int code) {
        if(code<1 || code>Count*3)return;
        const int slot=slot_of(code);
        data.next[slot]=uint8_t((bank_of(code)+1)%3);
        if(slot>=Heart && slot<Rewind)data.favorite=uint8_t(slot-Heart+1);
        if(slot==Night || slot==Event+1)data.night=uint8_t(slot==Night);
        if(!enabled)return;
        data.checksum=data.sum();
        const auto tmp=file+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        const HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)return; // In-memory order still works in read-only folders.
        DWORD n=0;
        const bool ok=WriteFile(h,&data,sizeof(data),&n,nullptr) && n==sizeof(data);
        CloseHandle(h);
        if(!ok || !MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING))DeleteFileW(tmp.c_str());
    }
};
} // namespace fm::dj::nina
