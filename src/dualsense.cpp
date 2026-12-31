// Vice Rewind | Read-only DualSense snapshots, native Windows path.
// Avoid a worker or a window hook. One bounded non-blocking drain per tick.
#include "dualsense.h"
#include <windows.h>
extern "C" {
#include <hidsdi.h>
}
#include <array>

namespace vice_ds {
namespace {
struct Reader {
    HANDLE file=INVALID_HANDLE_VALUE;
    HANDLE event=nullptr;
    OVERLAPPED op{};
    std::array<unsigned char,256> bytes{};
    DWORD size=0;
    bool pending=false;
    Recent reports{};
    Tick retry=0, lastPoll=0;
    void retire() {
        if (file!=INVALID_HANDLE_VALUE) {
            if (pending) {
                // The OS owns op and bytes until cancellation completes.
                // Normal input polling never waits for another report.
                CancelIoEx(file,&op);
                DWORD ignored=0;
                GetOverlappedResult(file,&op,&ignored,TRUE);
            }
            CloseHandle(file);
        }
        if (event) CloseHandle(event);
        *this=Reader{};
    }
    bool connect() {
        // Access only joystick collections identified as a Sony PS5 pad.
        // Enumerating raw devices does not register for window messages.
        std::array<RAWINPUTDEVICELIST,128> dev{};
        UINT count=static_cast<UINT>(dev.size());
        const UINT n=GetRawInputDeviceList(dev.data(),&count,sizeof(dev[0]));
        if (n==static_cast<UINT>(-1) || n>dev.size()) return false;
        for (UINT i=0;i<n;++i) {
            if (dev[i].dwType!=RIM_TYPEHID) continue;
            RID_DEVICE_INFO info{};
            UINT len=sizeof(info);
            info.cbSize=len;
            if (GetRawInputDeviceInfoW(dev[i].hDevice,RIDI_DEVICEINFO,&info,&len)==static_cast<UINT>(-1)) continue;
            const auto& h=info.hid;
            if (info.dwType!=RIM_TYPEHID || !supported(h.dwVendorId,h.dwProductId,h.usUsagePage,h.usUsage)) continue;
            wchar_t path[1024]{};
            len=static_cast<UINT>(std::size(path));
            const UINT got=GetRawInputDeviceInfoW(dev[i].hDevice,RIDI_DEVICENAME,path,&len);
            if (!got || got>=std::size(path)) continue;
            HANDLE fd=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
            if (fd==INVALID_HANDLE_VALUE) continue;
            PHIDP_PREPARSED_DATA data=nullptr;
            HIDP_CAPS caps{};
            bool compatible=false;
            if (HidD_GetPreparsedData(fd,&data)) {
                compatible=HidP_GetCaps(data,&caps)==HIDP_STATUS_SUCCESS &&
                    caps.UsagePage==1 && caps.Usage==5 && (caps.InputReportByteLength==64 ||
                    caps.InputReportByteLength==78 || caps.InputReportByteLength==10);
                HidD_FreePreparsedData(data);
            }
            if (!compatible) { CloseHandle(fd); continue; }
            event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
            if (!event) { CloseHandle(fd); return false; }
            file=fd;
            size=caps.InputReportByteLength;
            return true;
        }
        return false;
    }
    Sample next(Tick now) {
        if (file==INVALID_HANDLE_VALUE) {
            if (now<retry) return {};
            retry=now+2500;
            if (!connect()) return {};
        }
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
            reports.push(decode(bytes.data(),used),now);
            if (pass==63) {
                // Overloaded reader: do not act on a delayed button press.
                reports={};
                return {};
            }
        }
        retire();
        retry=now+1000;
        return {};
    }
};
Reader reader;
} // namespace
Sample poll(Tick now) { return reader.next(now); }
void close() { reader.retire(); }
bool foreground() {
    DWORD pid=0;
    const HWND front=GetForegroundWindow();
    return front && GetWindowThreadProcessId(front,&pid) && pid==GetCurrentProcessId();
}
} // namespace vice_ds
