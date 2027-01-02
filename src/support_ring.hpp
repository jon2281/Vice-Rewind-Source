// GPL-3.0. Opt-in export only. No file I/O, raw strings, gameplay footage or account data.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
namespace va_support {
enum class Event : uint32_t {
 air=1, rewind=2, radioReady=3, scene=4, sceneOver=5, seek=6, seekSkip=7, seekWait=8, seekChanged=9,
 host=10, bulletin=11, radioMenu=12, engine=13, carRadioOn=14, carRadioOff=15, injection=16,
 keyboard=20,ps4=21,ps5=22,pad=23,release=25,blocked=26,miss=27,steps=28,
 vehicle=31,poolStopped=32,unsupported=33,report=34,hostDeferred=35,attempt=36
};
struct Record {uint64_t tick; uint32_t event, value;};
constexpr unsigned capacity=512;
constexpr uint32_t magic=0x31525656;
struct Block {
 uint32_t tag,version,pid,product;
 volatile LONG sequence;
 uint32_t written;
 uint64_t start;
 Record items[capacity];
};
static_assert(sizeof(Record)==16 && sizeof(Block)==8224);
inline std::atomic_flag writing=ATOMIC_FLAG_INIT;
inline HANDLE handle=nullptr;
inline Block* view=nullptr;
inline void start(uint32_t product) noexcept {
 if(writing.test_and_set(std::memory_order_acquire))return;
 if(!view&&(product==1 || product==2)){
  wchar_t key[84]{};
  swprintf_s(key,L"Local\\ViceReport1-%lu-%u",GetCurrentProcessId(),product);
  HANDLE h=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Block),key);
  if(h){
   // Do not reuse a pre-created mapping, even on a PID collision.
   if(GetLastError()!=ERROR_ALREADY_EXISTS){
    auto* block=static_cast<Block*>(MapViewOfFile(h,FILE_MAP_WRITE,0,0,sizeof(Block)));
    if(block){
     block->version=1;block->pid=GetCurrentProcessId();block->product=product;
     block->written=0;block->sequence=0;block->start=GetTickCount64();
     MemoryBarrier();block->tag=magic;view=block;handle=h;
    }
   }
   if(!view)CloseHandle(h);
  }
 }
 writing.clear(std::memory_order_release);
}
inline void note(Event e, uint32_t value=0) noexcept {
 if(writing.test_and_set(std::memory_order_acquire))return;
 if(view){
  InterlockedIncrement(&view->sequence);
  view->items[view->written%capacity]={GetTickCount64(),static_cast<uint32_t>(e),value};
  ++view->written;
  InterlockedIncrement(&view->sequence);
 }
 writing.clear(std::memory_order_release);
}
inline void stop() noexcept {
 while(writing.test_and_set(std::memory_order_acquire))SwitchToThread();
 if(view){UnmapViewOfFile(view);view=nullptr;}
 if(handle){CloseHandle(handle);handle=nullptr;}
 writing.clear(std::memory_order_release);
}
// Select from the fixed log format *itself*. Never store or parse rendered
// names, format arguments, song titles, dialogue, web URLs or account details.
inline void radioFormat(const char* fmt)noexcept{
 if(!fmt)return;
 if(std::strncmp(fmt,"tenet:",6)==0){
  if(std::strstr(fmt,"restore confirmed"))note(Event::seek);
  else if(std::strstr(fmt,"skipped (insufficient"))note(Event::seekWait);
  else if(std::strstr(fmt,"skipped (source"))note(Event::seekChanged);
  else if(std::strstr(fmt,"skipped"))note(Event::seekSkip);
 }else if(std::strncmp(fmt,"vice-air:",9)==0&&std::strstr(fmt,"started"))note(Event::host);
 else if(std::strncmp(fmt,"vice-news: timed search requested",33)==0)note(Event::bulletin);
}
}
