// Local Vice Air integration for Tenet-VI v0.8.7. GPL-3.0.
// Single producer on the script thread. No audio callback, file I/O, or radio dependency.
#pragma once

#include <windows.h>
#include <cmath>
#include <cstddef>
#include <cwchar>

namespace vice_air {

struct Packet {
    volatile LONG rev;
    DWORD magic;
    DWORD phase;
    DWORD serial;
    ULONGLONG started_ms;
    ULONGLONG event_ms;
    DWORD back_ms;
    DWORD reserved[7];
};
static_assert(sizeof(Packet) == 64 && offsetof(Packet, rev) == 0 && offsetof(Packet, magic) == 4 &&
              offsetof(Packet, phase) == 8 && offsetof(Packet, serial) == 12 &&
              offsetof(Packet, started_ms) == 16 && offsetof(Packet, event_ms) == 24 &&
              offsetof(Packet, back_ms) == 32);

class Publisher {
    HANDLE mapping_ = nullptr;
    Packet* packet_ = nullptr;
    DWORD serial_ = 0;
    ULONGLONG started_ = 0;
    bool active_ = false;

    void publish(DWORD phase, DWORD back, ULONGLONG at) noexcept {
        // Both increments are full barriers. A reader accepts only an unchanged even revision.
        InterlockedIncrement(&packet_->rev);
        packet_->magic = 0x31544156u;
        packet_->phase = phase;
        packet_->serial = serial_;
        packet_->started_ms = started_;
        packet_->event_ms = at;
        packet_->back_ms = back;
        for (auto& n : packet_->reserved) n = 0;
        InterlockedIncrement(&packet_->rev);
    }

public:
    bool open() noexcept {
        if (packet_) return true;
        wchar_t name[64];
        if (swprintf_s(name, L"Local\\ViceAirTenetV1_%lu", GetCurrentProcessId()) < 0) return false;
        mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Packet), name);
        if (!mapping_) return false;
        packet_ = static_cast<Packet*>(MapViewOfFile(mapping_, FILE_MAP_WRITE, 0, 0, sizeof(Packet)));
        if (!packet_) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
            return false;
        }
        serial_ = GetTickCount() | 1u;
        // A reader might still hold the old view through a quick plugin reload.
        if (packet_->magic == 0x31544156u && packet_->serial == serial_ + 1u) ++serial_;
        started_ = 0;
        publish(0, 0, GetTickCount64());
        return true;
    }

    void start() noexcept {
        if (!packet_ || active_) return;
        active_ = true;
        if (++serial_ == 0) ++serial_;
        started_ = GetTickCount64();
        publish(1, 0, started_);
    }

    void finish(double seconds) noexcept {
        if (!active_) return;
        if (!std::isfinite(seconds) || seconds < 0.0 || seconds > 16.0) {
            cancel();
            return;
        }
        active_ = false;
        publish(2, static_cast<DWORD>(std::lround(seconds * 1000.0)), GetTickCount64());
    }

    void cancel() noexcept {
        if (!active_) return;
        active_ = false;
        publish(0, 0, GetTickCount64());
    }

    void close() noexcept {
        if (!packet_) return;
        active_ = false;
        publish(0, 0, GetTickCount64());
        UnmapViewOfFile(packet_);
        CloseHandle(mapping_);
        packet_ = nullptr;
        mapping_ = nullptr;
    }
};

}  // namespace vice_air
