// Offline layout adapter based on the UI read contract in ViceHook, src/pause.cpp
// and src/patterns.cpp for game 1.0.2.1. See third_party/vicehook-ui/LICENSE.
// The original buffers belong to the game. Only the parser's synchronous input
// on a matching HomeScreen is changed. No file writes, archive access, HUD,
// wallpaper edits, in-game pointers kept after a read, or extra mod loader.
#include "vice_home_resource.hpp"
#include "wheel_probe.hpp"
#include <atomic>
#include <windows.h>
#include <MinHook.h>

namespace vicehome {
namespace {
using Reader=uint64_t(*)(void*,void*,const uint8_t*,int,uint64_t,uint64_t);
Reader original=nullptr;
void* activeSite=nullptr;
bool attempted=false;
std::atomic_bool enabled{};
std::atomic_bool controlsRequested{},controlsReady{};
std::atomic_uint count{},inRead{},layouts{},landmarks{};
std::atomic<Layout> result{Layout::disabled};

// Only the public, known UI loader for this specific offline build. Refuse
// a different reader, an existing mod at the entry, or any uncertainty.
void* siteForBuild(uint8_t* base) noexcept {
    if(!base)return nullptr;
    constexpr unsigned char expected[]={0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x38,0x01,
                                       0x00,0x00,0x41,0x81,0x38,0x50,0x53,0x49,0x4e};
    const auto p=base+0x9df920;
    MEMORY_BASIC_INFORMATION block{};
    if(!VirtualQuery(p,&block,sizeof block) || block.State!=MEM_COMMIT ||
       (block.Protect&(PAGE_GUARD|PAGE_NOACCESS)) ||
       !(block.Protect&(PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)) ||
       p+sizeof expected>static_cast<uint8_t*>(block.BaseAddress)+block.RegionSize)return nullptr;
    return std::memcmp(p,expected,sizeof expected)==0?p:nullptr;
}

uint64_t withRow(void* loader,void* output,const uint8_t* bytes,int length,uint64_t u,uint64_t v){
    // The UI reader owns a contiguous buffer and parses it within this call.
    // Native and non-phone resources pass through with the original pointer.
    struct InProgress {
        InProgress(){++inRead;}
        ~InProgress(){--inRead;}
    } busy;
    if(!enabled.load(std::memory_order_acquire) || !bytes || length<4096 || length>512*1024 ||
       std::memcmp(bytes,"RBF0",4)!=0)
        return original(loader,output,bytes,length,u,v);
    ++layouts;
    Bytes edited;
    bool active=false;
    auto status=prepare({bytes,size_t(length)},edited,controlsRequested.load(),&active);
    if(status==Layout::other){
        // Only two landmark counts. No resource data or names leave the call.
        const std::string_view data((const char*)bytes,size_t(length));
        if(data.find("WPAN_AppList")!=data.npos || data.find("GRD_HomeScreenContent")!=data.npos)
            ++landmarks;
        return original(loader,output,bytes,length,u,v);
    }
    const bool apply=status==Layout::installed && !edited.empty();
    const auto rc=apply ? original(loader,output,edited.data(),int(edited.size()),u,v)
                        : original(loader,output,bytes,length,u,v);
    controlsReady.store(apply && active,std::memory_order_release);
    result.store(status,std::memory_order_release);
    ++count;
    return rc;
}
}
bool selectable() noexcept{return ready() && controlsReady.load(std::memory_order_acquire);}
bool start(bool buttons) noexcept {
    if(buttons)controlsRequested=true;
    if(attempted)return activeSite!=nullptr;
    attempted=true;
    result=Layout::unsupported;
    if(GetModuleHandleW(L"iMedia.asi") || GetModuleHandleW(L"iMedia.dll"))return false;
    auto p=siteForBuild(fm::find_game_base());
    if(!p)return false;
    const auto status=MH_Initialize();
    if(status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED)return false;
    if(MH_CreateHook(p,reinterpret_cast<void*>(&withRow),reinterpret_cast<void**>(&original))!=MH_OK)
        return false;
    result=Layout::pending;
    enabled=true;
    if(MH_EnableHook(p)!=MH_OK){
        enabled=false;result=Layout::unsupported;MH_RemoveHook(p);return false;
    }
    activeSite=p;
    return true;
}
Report report() noexcept {
    const auto n=count.load(std::memory_order_acquire);
    return {result.load(std::memory_order_acquire),n,layouts.load(),landmarks.load()};
}
void stop() noexcept {
    enabled=false;
    if(activeSite){
        const auto code=MH_DisableHook(activeSite);
        if(code==MH_OK || code==MH_ERROR_DISABLED){
            // Never free a reader's trampoline while the game is parsing a view.
            if(inRead.load()==0)MH_RemoveHook(activeSite);
            activeSite=nullptr;
        }
    }
    result=Layout::disabled;
}
} // namespace vicehome
