// Vice Rewind | Read-only native PS4 / PS5 input, revised 2027-01-01.
// Owners have stable storage until all outstanding I/O has completed.
#include "dualsense.h"
#include <windows.h>
extern "C" {
#include <hidsdi.h>
}
#include <array>

namespace vice_ds {
namespace {
struct Reader {
    HANDLE device=nullptr;
    Pad pad=Pad::none;
    HANDLE file=INVALID_HANDLE_VALUE;
    HANDLE event=nullptr;
    OVERLAPPED op{};
    std::array<unsigned char,78> bytes{};
    DWORD size=0;
    bool pending=false;
    Recent reports{};
    Tick lastPoll=0;
    void retire() {
        if (file!=INVALID_HANDLE_VALUE) {
            if (pending) {
                CancelIoEx(file,&op);
                DWORD ignored=0;
                GetOverlappedResult(file,&op,&ignored,TRUE);
            }
            CloseHandle(file);
        }
        if (event) CloseHandle(event);
        *this=Reader{};
    }
    bool connect(HANDLE handle,Pad kind) {
        wchar_t path[1024]{};
        UINT len=static_cast<UINT>(std::size(path));
        const UINT got=GetRawInputDeviceInfoW(handle,RIDI_DEVICENAME,path,&len);
        if (!got || got>=std::size(path)) return false;
        HANDLE fd=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if (fd==INVALID_HANDLE_VALUE) return false;
        PHIDP_PREPARSED_DATA data=nullptr;
        HIDP_CAPS caps{};
        bool compatible=false;
        if (HidD_GetPreparsedData(fd,&data)) {
            compatible=HidP_GetCaps(data,&caps)==HIDP_STATUS_SUCCESS &&
                caps.UsagePage==1 && caps.Usage==5 && validSize(kind,caps.InputReportByteLength);
            HidD_FreePreparsedData(data);
        }
        if (!compatible) { CloseHandle(fd); return false; }
        event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!event) { CloseHandle(fd); return false; }
        file=fd;
        device=handle;
        pad=kind;
        size=caps.InputReportByteLength;
        return true;
    }
    Sample next(Tick now) {
        // An input gap must not count as a held combination.
        const bool gap=lastPoll && (now<lastPoll || now-lastPoll>150);
        lastPoll=now;
        for (unsigned pass=0;pass<64;++pass) {
            DWORD used=0;
            if (!pending) {
                op={}; op.hEvent=event;
                ResetEvent(event);
                if (!ReadFile(file,bytes.data(),size,&used,&op)) {
                    if (GetLastError()==ERROR_IO_PENDING) {
                        pending=true;
                        return gap ? Sample{} : reports.read(now);
                    }
                    break;
                }
            } else {
                if (!GetOverlappedResult(file,&op,&used,FALSE)) {
                    if (GetLastError()==ERROR_IO_INCOMPLETE) return gap ? Sample{} : reports.read(now);
                    pending=false;
                    break;
                }
                pending=false;
            }
            if (!used || used>size) break;
            if (used!=size && !(size==78 && used==10 && bytes[0]==0x01)) {
                reports={};
                return {};
            }
            reports.push(decode(pad,bytes.data(),used),now);
            if (pass==63) {
                // Overloaded reader: do not act on a delayed button press.
                reports={};
                return {};
            }
        }
        retire();
        return {};
    }
};
std::array<Reader,padCount> readers{};
Selection selection{};
Tick nextScan=0;
bool inaccessible=false;
#ifdef VICE_REWIND_PAD_CHECK
bool directDS4=false;
#endif

void discover() {
    // No window registration, feature commands, output writes or driver changes.
    std::array<RAWINPUTDEVICELIST,512> dev{};
    UINT count=static_cast<UINT>(dev.size());
    const UINT n=GetRawInputDeviceList(dev.data(),&count,sizeof(dev[0]));
    if (n==static_cast<UINT>(-1) || n>dev.size()) return;
    bool blocked=false;
    for (UINT i=0;i<n;++i) {
        if (dev[i].dwType!=RIM_TYPEHID || !dev[i].hDevice) continue;
        Reader* slot=nullptr;
        bool known=false;
        for (auto& r:readers) {
            if (r.device==dev[i].hDevice) { known=true; break; }
            if (!slot && !r.device) slot=&r;
        }
        if (known) continue;
        if (!slot) break;
        RID_DEVICE_INFO info{};
        UINT len=sizeof(info);
        info.cbSize=len;
        if (GetRawInputDeviceInfoW(dev[i].hDevice,RIDI_DEVICEINFO,&info,&len)!=sizeof(info) ||
            info.dwType!=RIM_TYPEHID) continue;
        const auto& h=info.hid;
        const auto kind=identify(h.dwVendorId,h.dwProductId,h.usUsagePage,h.usUsage);
        if (kind==Pad::none) continue;
#ifdef VICE_REWIND_PAD_CHECK
        if (isPS4(kind)!=directDS4) continue;
#endif
        if (!slot->connect(dev[i].hDevice,kind) && isPS4(kind)) blocked=true;
    }
    inaccessible=blocked;
}
} // namespace

#ifdef VICE_REWIND_PAD_CHECK
void checkOnly(bool ds4) { directDS4=ds4; }
#endif
Sample poll(Tick now) {
    if (now>=nextScan) {
        discover();
        nextScan=now+2500;
    }
    Samples fresh{};
    for (std::size_t i=0;i<readers.size();++i) {
        if (!readers[i].device) continue;
        fresh[i]=readers[i].next(now);
    }
    return selection.pick(fresh);
}
bool ps4Unavailable() { return inaccessible; }
void close() {
    for (auto& r:readers) r.retire();
    selection={};
    nextScan=0;
    inaccessible=false;
}
bool foreground() {
    DWORD pid=0;
    const HWND front=GetForegroundWindow();
    return front && GetWindowThreadProcessId(front,&pid) && pid==GetCurrentProcessId();
}
} // namespace vice_ds
