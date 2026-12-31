#include "main.h"

#include "tasks.h"

#include <cstring>

namespace tasks {
namespace {

// Build 1.0.2.1. The ped task component has five trees; the first, at +0xA80, is what the body does, one slot per priority.
// Vehicles have their own CVehicleIntelligence component (0x4FE39F0) with 4 task trees: T0 (+0x78) primary driving mission,
// T1 (+0x80) secondary, T2 (+0x88) tertiary, T3 (+0x90) temp-action / crash-brake / swerve overrides.
constexpr size_t kEntityOf = 0x4372D0, kTaskComp = 0x4DA10F0, kGiveTask = 0x1A5F680, kTaskPool = 0xAB56668;
constexpr size_t kVehIntelComp = 0x4FE39F0, kSetVehTask = 0x12129F0, kClearVehT0 = 0x56B8B70, kClearVehT3 = 0x3797B0, kResetVehCtrl = 0x56B8E60;
constexpr size_t kPureCall = 0x5F40510;
constexpr size_t kRoots = 0xA80, kRunning = 0x350, kRunningCount = 0x3B8;
constexpr int kSlots = 6;
constexpr uint32_t kScriptTask = 0xFC;  // what TASK_WANDER_STANDARD announces itself as
// The game stops dead when its pool of 2500 tasks runs out, so copies stay well clear of that.
constexpr int kMostHeld = 700;  // room for both peds and active vehicles on busy streets
constexpr uint32_t kPoolLimit = 1700;

int g_held = 0;
bool g_abandoned = false;

uint8_t* gameImage() {
    size_t size = 0;
    auto* g = getGameVersion() == 1794606036 ? static_cast<uint8_t*>(getGameImage(&size)) : nullptr;
    return g && !memcmp(g + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13) &&
                   !memcmp(g + kTaskComp, "\x89\xc8\x25\x00\x00\x3e\x00\x3d\x00\x00\x06\x00", 12) &&
                   !memcmp(g + kGiveTask, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53\x48\x83\xec\x78", 16)
               ? g
               : nullptr;
}

bool hasVehicleIntel(uint8_t* g) {
    return g && !memcmp(g + kVehIntelComp, "\x89\xc8\x25\x00\x00\x3e\x00\x3d\x00\x00\x04\x00\x75", 13) &&
           !memcmp(g + kSetVehTask, "\x56\x57\x53\x48\x83\xec\x30\x48\x83\x3a\x00\x48\x89", 13) &&
           !memcmp(g + kClearVehT0, "\x56\x57\x53\x48\x83\xec\x20\xf6\x41\x08\x01\x75\x16", 13) &&
           !memcmp(g + kClearVehT3, "\x56\x57\x48\x83\xec\x28\xf6\x41\x08\x01\x75\x2e\x48", 13) &&
           !memcmp(g + kResetVehCtrl, "\x56\x57\x48\x83\xec\x38\x48\x83\xe1\xf0\x8b\x89\x9c", 13);
}

uint8_t* game() {
    static uint8_t* g = gameImage();
    return g;
}

bool vehIntelReady() {
    static const bool ok = hasVehicleIntel(game());
    return ok;
}

uint32_t hashSubtasks(uint8_t* t, int depth) {
    if (!t || depth > 4) return 0;
    const uint32_t d0 = *reinterpret_cast<uint32_t*>(t + 0xD0);
    uint32_t h = (d0 & 0x7FFu) * 0x9E3779B1u;
    const int n = *reinterpret_cast<int*>(t + 0x68);
    if (n <= 0 || n > 8) return h;
    for (int i = 0; i < n; i++) {
        auto* sub = *reinterpret_cast<uint8_t**>(t + 0x20 + static_cast<size_t>(i) * 8);
        if (sub) h = h * 31u + hashSubtasks(sub, depth + 1);
    }
    return h;
}

bool readVehicleGuarded(uint8_t* g, const Entity* e, VehicleDoing* out) {
    __try {
        auto* veh = reinterpret_cast<uint8_t* (*)(const Entity*)>(g + kEntityOf)(e);
        if (!veh || veh[0x30] != 2) return false;
        auto* comp = reinterpret_cast<uint8_t* (*)(uint32_t)>(g + kVehIntelComp)(*reinterpret_cast<uint32_t*>(veh + 0x9C));
        if (!comp || (comp[8] & 1)) return false;
        if (auto* tree0 = *reinterpret_cast<uint8_t**>(comp + 0x78)) {
            const int act = *reinterpret_cast<int*>(tree0 + 0x10);
            const int cnt = *reinterpret_cast<int*>(tree0 + 0x50);
            if (act >= 0 && act < cnt && cnt <= 12) {
                if (auto* t = *reinterpret_cast<uint8_t**>(tree0 + 0x20 + static_cast<size_t>(act) * 8)) {
                    out->primary.root = reinterpret_cast<uintptr_t>(t);
                    out->primary.serial = *reinterpret_cast<uint32_t*>(t + 8);
                    out->primary.type = static_cast<uint16_t>(*reinterpret_cast<uint32_t*>(t + 0xD0) & 0x7FFu);
                    out->primary.slot = static_cast<int8_t>(act);
                    out->primary.chain = hashSubtasks(t, 0);
                }
            }
        }
        if (auto* tree3 = *reinterpret_cast<uint8_t**>(comp + 0x90)) {
            const int act = *reinterpret_cast<int*>(tree3 + 0x10);
            const int cnt = *reinterpret_cast<int*>(tree3 + 0x50);
            if (act >= 0 && act < cnt && cnt <= 12) {
                if (auto* t3 = *reinterpret_cast<uint8_t**>(tree3 + 0x20 + static_cast<size_t>(act) * 8)) {
                    out->tempType = static_cast<uint16_t>(*reinterpret_cast<uint32_t*>(t3 + 0xD0) & 0x7FFu);
                    out->tempSerial = *reinterpret_cast<uint32_t*>(t3 + 8);
                }
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readGuarded(uint8_t* g, const Entity* e, Doing* out) {
    __try {
        auto* ped = reinterpret_cast<uint8_t* (*)(const Entity*)>(g + kEntityOf)(e);
        if (!ped || ped[0x30] != 3) return false;
        auto* comp = reinterpret_cast<uint8_t* (*)(uint32_t)>(g + kTaskComp)(*reinterpret_cast<uint32_t*>(ped + 0x9C));
        if (!comp) return false;
        auto** roots = reinterpret_cast<uint8_t**>(comp + kRoots);
        for (int i = 0; i < kSlots; i++) {
            if (!roots[i]) continue;
            out->root = reinterpret_cast<uintptr_t>(roots[i]);
            out->serial = *reinterpret_cast<uint32_t*>(roots[i] + 8);
            out->type = static_cast<uint16_t>(*reinterpret_cast<uint32_t*>(roots[i] + 0xD0) & 0x7FF);
            out->slot = static_cast<int8_t>(i);
            break;
        }
        if (out->slot < 0) return false;
        const int n = *reinterpret_cast<int*>(comp + kRunningCount);
        const auto* running = reinterpret_cast<uint32_t*>(comp + kRunning);
        for (int i = 0; i < n && i < 26; i++)
            if (!(running[i] >> 12 & 15) && static_cast<int>(running[i] >> 8 & 15) == out->slot) out->chain += (running[i] >> 16) * 0x9E3779B1u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Pool { uint8_t* items; uint32_t stride, capacity, used; };

void* copyGuarded(uint8_t* g, uint8_t* task) {
    __try {
        const auto* pool = *reinterpret_cast<Pool**>(g + kTaskPool);
        if (!pool || pool->used > kPoolLimit || task < pool->items || task >= pool->items + static_cast<size_t>(pool->stride) * pool->capacity) return nullptr;
        auto** vtable = *reinterpret_cast<void***>(task);
        if (!vtable || !vtable[4] || vtable[4] == g + kPureCall) return nullptr;
        return reinterpret_cast<void* (*)(void*)>(vtable[4])(task);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void destroy(void* task) {
    __try {
        reinterpret_cast<void (***)(void*, uint32_t)>(task)[0][0](task, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool giveGuarded(uint8_t* g, const Entity* e, void* task) {
    __try {
        reinterpret_cast<void (*)(const Entity*, void*, uint32_t, float, float, bool, bool, bool, bool)>(g + kGiveTask)(e, task, kScriptTask, 0, 0, false, false, false, false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool clearVehT3Guarded(uint8_t* g, const Entity* e) {
    __try {
        auto* veh = reinterpret_cast<uint8_t* (*)(const Entity*)>(g + kEntityOf)(e);
        if (!veh || veh[0x30] != 2) return false;
        auto* comp = reinterpret_cast<uint8_t* (*)(uint32_t)>(g + kVehIntelComp)(*reinterpret_cast<uint32_t*>(veh + 0x9C));
        if (!comp || (comp[8] & 1)) return false;
        reinterpret_cast<void (*)(uint8_t*)>(g + kClearVehT3)(comp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool clearVehT0Guarded(uint8_t* g, const Entity* e) {
    __try {
        auto* veh = reinterpret_cast<uint8_t* (*)(const Entity*)>(g + kEntityOf)(e);
        if (!veh || veh[0x30] != 2) return false;
        auto* comp = reinterpret_cast<uint8_t* (*)(uint32_t)>(g + kVehIntelComp)(*reinterpret_cast<uint32_t*>(veh + 0x9C));
        if (!comp || (comp[8] & 1)) return false;
        reinterpret_cast<void (*)(uint8_t*, bool)>(g + kClearVehT0)(comp, true);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void resetVehCtrlGuarded(uint8_t* g, const Entity* e) {
    __try {
        auto* veh = reinterpret_cast<uint8_t* (*)(const Entity*)>(g + kEntityOf)(e);
        if (!veh || veh[0x30] != 2) return;
        reinterpret_cast<void (*)(uint8_t*)>(g + kResetVehCtrl)(veh);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool setVehTaskGuarded(uint8_t* g, const Entity* e, void* task) {
    __try {
        auto* veh = reinterpret_cast<uint8_t* (*)(const Entity*)>(g + kEntityOf)(e);
        if (!veh || veh[0x30] != 2) {
            destroy(task);
            return false;
        }
        void* slot = task;
        return reinterpret_cast<bool (*)(uint8_t*, void**)>(g + kSetVehTask)(veh, &slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

bool same(const Doing& a, const Doing& b) { return a.slot == b.slot && a.root == b.root && a.serial == b.serial && a.type == b.type; }

Doing read(const Entity& e, const Doing* before, bool wantCopy) {
    Doing d;
    if (!game() || !readGuarded(game(), &e, &d)) return {};
    if (before && same(*before, d)) d.copy = before->copy;
    if (!d.copy && wantCopy && g_held < kMostHeld) {
        if (void* task = copyGuarded(game(), reinterpret_cast<uint8_t*>(d.root))) {
            g_held++;
            d.copy = std::shared_ptr<void>(task, [](void* t) { if (!g_abandoned) destroy(t), g_held--; });
        }
    }
    return d;
}

bool give(const Entity& e, const Doing& then) {
    if (!game() || !then.copy) return false;
    void* task = copyGuarded(game(), static_cast<uint8_t*>(then.copy.get()));
    return task && giveGuarded(game(), &e, task);
}

VehicleDoing readVehicle(const Entity& e, const VehicleDoing* before, bool wantCopy) {
    VehicleDoing vd;
    if (!vehIntelReady() || !readVehicleGuarded(game(), &e, &vd)) return {};
    if (vd.primary.root) {
        if (before && same(before->primary, vd.primary)) vd.primary.copy = before->primary.copy;
        if (!vd.primary.copy && wantCopy && g_held < kMostHeld) {
            if (void* task = copyGuarded(game(), reinterpret_cast<uint8_t*>(vd.primary.root))) {
                g_held++;
                vd.primary.copy = std::shared_ptr<void>(task, [](void* t) { if (!g_abandoned) destroy(t), g_held--; });
            }
        }
    }
    return vd;
}

bool restoreVehicle(const Entity& e, const VehicleDoing& then, bool forceFresh) {
    if (!vehIntelReady()) return false;
    VehicleDoing now_;
    if (!readVehicleGuarded(game(), &e, &now_)) return false;
    bool changed = false;
    if (now_.tempType != 0 && (then.tempType == 0 || now_.tempType != then.tempType || now_.tempSerial != then.tempSerial))
        changed |= clearVehT3Guarded(game(), &e);
    const bool primaryDiff = !same(now_.primary, then.primary) || now_.primary.chain != then.primary.chain;
    if (then.primary.copy) {
        if (primaryDiff || changed || forceFresh) {
            if (void* task = copyGuarded(game(), static_cast<uint8_t*>(then.primary.copy.get())))
                changed |= setVehTaskGuarded(game(), &e, task);
        }
    } else if (then.primary.slot < 0 && now_.primary.slot >= 0) {
        changed |= clearVehT0Guarded(game(), &e);
    }
    if (changed) resetVehCtrlGuarded(game(), &e);
    return changed;
}

int held() { return g_held; }
void abandon() { g_abandoned = true; }

}  // namespace tasks
