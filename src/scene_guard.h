// Local Vice Air test. GPL-3.0. The radio owns and resets the manual-reset
// event. This plugin only observes it from its main script fiber.
#pragma once
#include <windows.h>
#include <atomic>
#include <cwchar>

namespace vice_scene {
inline std::atomic<bool> paused{false};
inline bool blocked() noexcept { return paused.load(std::memory_order_acquire); }

class Guard {
    wchar_t name_[64]{};
    bool holding_ = false, waitingForRelease_ = false;
    ULONGLONG lastSeen_ = 0;
public:
    enum class Edge { clear, enter, hold, leave };
    static constexpr ULONGLONG grace = 250;
    bool reported() noexcept {
        if (!*name_ && swprintf_s(name_, L"Local\\ViceAirSceneV1-%lu", GetCurrentProcessId()) < 0) return false;
        // Never hold the last reference if the producer unloads while signalled.
        HANDLE event = OpenEventW(SYNCHRONIZE, FALSE, name_);
        if (!event) return false;
        const bool active = WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
        CloseHandle(event);
        return active;
    }
    Edge step(bool scene, ULONGLONG now) noexcept {
        if (scene) {
            lastSeen_ = now;
            if (!holding_) {
                holding_ = waitingForRelease_ = true;
                return Edge::enter;
            }
        }
        if (!holding_) return Edge::clear;
        if (now - lastSeen_ < grace) return Edge::hold;
        holding_ = false;
        return Edge::leave;
    }
    void requireRelease() noexcept {waitingForRelease_=true;}
    bool armed(bool key, bool lb, bool rb) noexcept {
        if (holding_) return false;
        if (!waitingForRelease_) return true;
        if (!key && !lb && !rb) waitingForRelease_ = false;
        return false;  // Only a new press can rewind.
    }
};
} // namespace vice_scene
