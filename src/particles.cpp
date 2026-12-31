#include "particles.h"
#include "scene_guard.h"

#include <algorithm>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "main.h"

namespace particles {
namespace {

// A cloud ("emitter") has two lists of particles, last frame's and this frame's. Each frame the game asks for room
// (kSpawn), reserves it, ages last frame's list into this frame's (kUpdate), then adds the new ones (kBirth).
constexpr size_t kSpawn = 0x4EBD500, kRequest = 0x4EBD530, kUpdate = 0x4FD2F00, kBirth = 0x4AD8E20, kAppend = 0x4FD37C0,
                 kFill = 0x55A5BA0, kSee = 0x5125A50, kShow = 0x51259D0, kDraw = 0x50E1E20;  // is its box in view; its place for the drawing side; its points, and the box
// What a cloud's particles do each frame, piece by piece. With no time passing, only what must be done again to be seen:
// colour, and light or lit fog. At most kChunk particles at a time, as the game does.
constexpr size_t kModules = 0x126950;
constexpr int kChunk = 256;
// Makes a cloud from its rule, on the processor or on the graphics card as one byte of the rule says.
constexpr size_t kMake = 0x17F570, kOnCard = 0x80, kNames = 0x40;
// An effect owns up to 32 clouds. Each frame it is updated (kEffect); once finished, the game asks to destroy it
// (kDestroy) every frame until that is done, so refusing keeps it alive, empty and unseen, for a rewind to fill again.
constexpr size_t kEffect = 0x511D60, kDestroy = 0x397570, kKill = 0x397460, kStop = 0x70C80, kCloudOf = 0x4ED1510;
constexpr size_t kEffectPool = 0xA92EA38, kEffectGenerations = 0xA92EA20, kEffectSize = 0x10A0;
constexpr size_t kEffectPoolCap = 512;
constexpr size_t kInUse = 0x400;            // in the generations' memory: a bit for each effect slot that is taken
constexpr size_t kPhase = 0x2C3;            // byte in an effect: 1 playing, 2 stopping, 3 finished
constexpr size_t kFreeEffectHeadroom = 64;  // slots of the 512 left to the game's new explosions and fire
constexpr size_t kMaxHeld = 96;             // never hold more than 96 finished effects (only CPU-particle effects are held)
constexpr size_t kHardMaxHeld = 112;        // temporary headroom while evicted victims are destroyed on the next tick
constexpr size_t kLastList = 0x6DCC3A0, kThisList = 0x6DCC3A4, kBuffers = 0x6DCC390;  // which of the two is last frame's; their memory
constexpr size_t kPool = 0xA92EA40, kGenerations = 0xA92EA28;  // the clouds, and how often each slot was reused
constexpr size_t kCloudSize = 0x590, kList = 0x390, kType = 0x380, kRule = 0x90, kPlace = 0x230, kBox = 0x240, kFirstId = 0x3DC, kLastId = 0x3E4, kId = 0x8C;  // the last three: which particles are drawn
constexpr size_t kHidden = 0xC57;  // in an effect
constexpr double kHistory = 15.5, kEvery = 1.0 / 32;

struct Point { uint8_t raw[0xB0]; };
static_assert(sizeof(Point) == 0xB0);
struct Corner { float v[4]; };
struct Frame {
    double t;
    std::vector<Point> points;
};
struct Cloud {
    uint16_t generation = 0;
    int peakPoints = 0;  // largest CPU particle count seen for this generation
    std::deque<Frame> frames;
};

// What changes in an effect and in a cloud as they play: place, ages, state, how much is left to emit. No pointers.
struct Range { size_t offset, size; };
constexpr Range kEffectState[] = {{0x190, 0x100}, {0x2A0, 0x28}, {0x2F0, 0x10}, {0x360, 4}, {0x3C0, 4}, {0xC3C, 4}};
// 0x200..0x274: where it is drawn.
constexpr Range kCloudState[] = {{0x60, 0x18}, {0x200, 0x74}, {0x3AC, 0x2C}};
struct EffectFrame {
    double t;
    std::vector<uint8_t> state;
};
struct Effect {
    uint16_t generation = 0;
    bool doomed = false;  // born after the moment we went back to
    bool undone = false;  // the same, killed or not yet: never kept
    int shown = -1;       // rewinding: the phase we last wrote in it
    bool ended = false;   // its owner stopped it, before or during the rewind, and will not do it again
    double endAt = -1;    // so once let go we stop it ourselves, at this moment
    double lastSeen = 0;
    std::deque<EffectFrame> frames;
};
struct HeldEffect {
    double since = 0;
    int peakPoints = 0;
    bool evict = false;  // marked to be released on the game's next onDestroy call
};

using EffectUpdate = void (*)(uint8_t*, float, void*, void*);
using EffectCall = void (*)(uint8_t*);
using CloudOf = uint8_t* (*)(uint32_t);
using Spawn = void (*)(uint8_t*, void*, float, bool);
using Update = void (*)(uint8_t*, void*, void*, float);
using Request = void (*)(void*, int);
using Append = void (*)(void*, const void*);
using Fill = void (*)(void*);
struct Points {
    Point* first;
    int count;
};
using Modules = void (*)(void*, void*, uint8_t*, void*, float, Points*, uint16_t, bool);
using Make = uint64_t (*)(uint8_t*, uint32_t);

uint8_t* g_game;
Spawn g_spawn;
Update g_update, g_birth;
Make g_make;
std::mutex g_lock;
std::unordered_map<uint8_t*, Cloud> g_clouds;
std::unordered_map<uint8_t*, Effect> g_effects;
std::unordered_map<uint8_t*, HeldEffect> g_held;  // finished effects kept alive for rewind
EffectUpdate g_effect;
EffectCall g_destroy;
std::atomic<double> g_now{0}, g_target{0};
std::atomic<bool> g_rewinding{false};
std::atomic<int> g_emitters, g_points, g_gpu, g_restored, g_clipped, g_evicted;
Stats g_last{};
size_t g_bytes = 0;
double g_worst = 0;

template <class T> T& at(void* base, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(base) + offset); }

Point* listOf(uint8_t* cloud, size_t whose, int* count) {
    const int which = at<int>(g_game, whose);
    *count = at<int>(cloud, kList + 8 + which * 4);
    return at<Point*>(g_game, kBuffers + which * 8) + at<int>(cloud, kList + which * 4);
}

const Point* lastList(uint8_t* cloud, int* count) { return listOf(cloud, kLastList, count); }

// Sparks and what explosions throw are few and short-lived: on the processor they can be recorded like the rest.
// shortcut: the graphics card's other clouds (flames, rain, insects) still only go forward: 5952 particles is all there is.
uint64_t onMake(uint8_t* rule, uint32_t owner) {
    if (rule && rule[kOnCard] == 1) {
        for (int i = 0; i < 2; i++) {
            const char* name = at<const char*>(rule, kNames + i * 8);
            if (name && (strstr(name, "exp_") || strstr(name, "spark") || strstr(name, "ember"))) rule[kOnCard] = 0;
        }
    }
    return g_make(rule, owner);
}

uint16_t generationOf(uint8_t* cloud) {
    const size_t index = static_cast<size_t>(cloud - at<uint8_t*>(g_game, kPool)) / kCloudSize;
    return at<uint16_t*>(g_game, kGenerations)[index];
}

uint16_t effectGenerationOf(uint8_t* effect) {
    const size_t index = static_cast<size_t>(effect - at<uint8_t*>(g_game, kEffectPool)) / kEffectSize;
    return at<uint16_t*>(g_game, kEffectGenerations)[index];
}

// Calls f(memory, size) for every piece of state of an effect and its clouds, always in the same order.
template <class F> void eachPiece(uint8_t* effect, F f) {
    for (const Range& r : kEffectState) f(effect + r.offset, r.size);
    void* rule = at<void*>(effect, 0);
    if (!rule) return;
    const int clouds = std::min<int>(at<uint16_t>(rule, 0x40), 32);
    for (int i = 0; i < clouds; i++) {
        uint8_t* cloud = reinterpret_cast<CloudOf>(g_game + kCloudOf)(at<uint32_t>(effect, 8 + i * 12));
        if (cloud && at<int>(cloud, kType) == 1) g_gpu++;
        for (const Range& r : kCloudState) f(cloud ? cloud + r.offset : nullptr, r.size);
    }
}

// Sum of peak recorded CPU particle counts across an effect's clouds (caller holds g_lock).
int effectPeakPoints(uint8_t* effect) {
    void* rule = at<void*>(effect, 0);
    if (!rule) return 0;
    const int clouds = std::min<int>(at<uint16_t>(rule, 0x40), 32);
    int total = 0;
    for (int i = 0; i < clouds; i++) {
        uint8_t* cloud = reinterpret_cast<CloudOf>(g_game + kCloudOf)(at<uint32_t>(effect, 8 + i * 12));
        if (!cloud || at<int>(cloud, kType) == 1) continue;
        const auto it = g_clouds.find(cloud);
        if (it != g_clouds.end() && it->second.generation == generationOf(cloud)) total += it->second.peakPoints;
    }
    return total;
}

int effectsInUse() {
    if (!g_game) return 0;  // not this build of the game: nothing is hooked
    const auto* used = reinterpret_cast<const uint64_t*>(at<uint8_t*>(g_game, kEffectGenerations) + kInUse);
    size_t taken = 0;
    for (size_t i = 0; i < kEffectPoolCap / 64; i++) taken += std::bitset<64>(used[i]).count();
    return static_cast<int>(taken);
}

// How many finished effects may be held right now: they only ever take slots the game can spare.
size_t dynamicHeldCap() {
    const size_t taken = static_cast<size_t>(effectsInUse());
    size_t held = 0;
    for (const auto& [effect, h] : g_held) held += !h.evict;
    const size_t others = taken > held ? taken - held : 0;
    return others + kFreeEffectHeadroom >= kEffectPoolCap ? 0 : std::min(kMaxHeld, kEffectPoolCap - kFreeEffectHeadroom - others);
}

// Mark the oldest / sparsest held effects for release whenever pool pressure shrinks dynamicHeldCap.
void trimHeldLocked() {
    const size_t cap = dynamicHeldCap();
    size_t activeHeld = 0;
    for (const auto& [ptr, h] : g_held)
        if (!h.evict) activeHeld++;
    while (activeHeld > cap) {
        auto victim = g_held.end();
        for (auto it = g_held.begin(); it != g_held.end(); ++it) {
            if (it->second.evict) continue;
            if (victim == g_held.end() ||
                (it->second.peakPoints < victim->second.peakPoints) ||
                (it->second.peakPoints == victim->second.peakPoints && it->second.since < victim->second.since)) {
                victim = it;
            }
        }
        if (victim == g_held.end()) break;
        victim->second.evict = true;
        activeHeld--;
        g_evicted++;
    }
}

void drop(Frame& f) { g_bytes -= f.points.size() * sizeof(Point); }

// The recorded frame shown at the target time, or null when this cloud didn't exist yet.
const Frame* shown(uint8_t* cloud) {
    const auto it = g_clouds.find(cloud);
    if (it == g_clouds.end() || it->second.generation != generationOf(cloud)) return nullptr;
    const auto& frames = it->second.frames;
    const auto next = std::upper_bound(frames.begin(), frames.end(), g_target.load(), [](double t, const Frame& f) { return t < f.t; });
    return next == frames.begin() ? nullptr : &*(next - 1);
}

void record(uint8_t* cloud) {
    const auto start = std::chrono::steady_clock::now();
    int count = 0;
    const Point* points = lastList(cloud, &count);
    count = std::clamp(count, 0, 5952);
    g_emitters++;
    g_points += count;
    const double now = g_now;
    std::lock_guard<std::mutex> lock(g_lock);
    if (vice_scene::blocked()) return;
    Cloud& c = g_clouds[cloud];
    const uint16_t generation = generationOf(cloud);
    if (c.generation != generation) {
        for (Frame& f : c.frames) drop(f);
        c.frames.clear();
        c.generation = generation;
        c.peakPoints = 0;
    }
    if (count > c.peakPoints) c.peakPoints = count;
    if (!c.frames.empty() && now - c.frames.back().t < kEvery) return;
    c.frames.push_back({now, {points, points + count}});
    g_bytes += count * sizeof(Point);
    while (c.frames.front().t < now - kHistory) {
        drop(c.frames.front());
        c.frames.pop_front();
    }
    g_worst = std::max(g_worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

void onEffect(uint8_t* effect, float dt, void* a, void* b) {
    bool kill = false, stop = false;
    {
        std::unique_lock<std::mutex> lock(g_lock);
        if (vice_scene::blocked()) { lock.unlock(); return g_effect(effect, dt, a, b); }
        const uint16_t generation = effectGenerationOf(effect);
        if (g_rewinding) {
            dt = 0;
            const auto it = g_effects.find(effect);
            if (it != g_effects.end() && it->second.generation == generation) {
                const auto& frames = it->second.frames;
                const auto next = std::upper_bound(frames.begin(), frames.end(), g_target.load(), [](double t, const EffectFrame& f) { return t < f.t; });
                Effect& e = it->second;
                const int phase = effect[kPhase];
                if (phase >= 2 && phase != e.shown) {
                    if (e.shown >= 0) e.endAt = 0;  // asked for during the rewind: right after it
                    e.ended = true;
                }
                if (next != frames.begin()) {
                    const std::vector<uint8_t>& state = (next - 1)->state;
                    size_t from = 0;
                    eachPiece(effect, [&](uint8_t* memory, size_t size) {
                        if (memory && from + size <= state.size()) memcpy(memory, &state[from], size);
                        from += size;
                    });
                    e.shown = effect[kPhase];
                }
            }
        } else {
            const auto hit = g_held.find(effect);
            if (hit != g_held.end() && hit->second.evict) {
                kill = true;
            } else {
                Effect& e = g_effects[effect];
                if (e.generation != generation) e = {generation};
                e.lastSeen = g_now.load();
                kill = e.doomed;
                e.doomed = false;
                if (e.endAt >= 0 && g_now >= e.endAt) {
                    e.endAt = -1;
                    stop = effect[kPhase] == 1;
                }
                if (!kill && (e.frames.empty() || g_now - e.frames.back().t >= kEvery)) {
                    EffectFrame f{g_now, {}};
                    eachPiece(effect, [&](uint8_t* memory, size_t size) {
                        if (memory) f.state.insert(f.state.end(), memory, memory + size);
                        else f.state.resize(f.state.size() + size);
                    });
                    e.frames.push_back(std::move(f));
                    while (e.frames.front().t < g_now - kHistory) e.frames.pop_front();
                }
            }
        }
    }
    if (kill) reinterpret_cast<EffectCall>(g_game + kKill)(effect);
    else if (stop) reinterpret_cast<EffectCall>(g_game + kStop)(effect);
    g_effect(effect, dt, a, b);
}

void onDestroy(uint8_t* effect) {
    {
        std::unique_lock<std::mutex> lock(g_lock);
        if (vice_scene::blocked()) {
            g_held.erase(effect);
            g_effects.erase(effect);
            lock.unlock();
            return g_destroy(effect);
        }
        if (g_rewinding) return;
        const double now = g_now.load();
        const auto it = g_held.find(effect);
        const auto known = g_effects.find(effect);
        if (known != g_effects.end() && known->second.undone && known->second.generation == effectGenerationOf(effect)) {
            g_held.erase(effect);  // it never was: kept, its light would go on shining for the 15 s
            g_effects.erase(known);
        } else if (it != g_held.end()) {
            if (!it->second.evict && now - it->second.since < kHistory) return;
            g_held.erase(it);
            g_effects.erase(effect);
        } else {
            const int peak = effectPeakPoints(effect);
            // Effects with 0 recorded CPU particles (GPU-only or empty ambient effects) show nothing on rewind:
            // never hold them in the 512-slot pool so new explosions and fire always have plenty of room to spawn.
            if (peak <= 0) {
                g_effects.erase(effect);
            } else {
                const size_t cap = dynamicHeldCap();
                size_t activeHeld = 0;
                for (const auto& [ptr, h] : g_held)
                    if (!h.evict) activeHeld++;
                if (activeHeld < cap) {
                    g_held.emplace(effect, HeldEffect{now, peak, false});
                    return;
                }
                // Full: evict the sparsest/oldest held effect so fresh explosions/fire always get a slot.
                auto victim = g_held.end();
                for (auto cand = g_held.begin(); cand != g_held.end(); ++cand) {
                    if (cand->second.evict) continue;
                    if (cand->second.peakPoints > peak && now - cand->second.since < 4.0) continue;
                    if (victim == g_held.end() ||
                        (cand->second.peakPoints < victim->second.peakPoints) ||
                        (cand->second.peakPoints == victim->second.peakPoints && cand->second.since < victim->second.since)) {
                        victim = cand;
                    }
                }
                if (victim != g_held.end() && g_held.size() < kHardMaxHeld) {
                    victim->second.evict = true;
                    g_held.emplace(effect, HeldEffect{now, peak, false});
                    g_evicted++;
                    return;
                }
                g_effects.erase(effect);
            }
        }
    }
    g_destroy(effect);
}

void onSpawn(uint8_t* cloud, void* effect, float dt, bool paused) {
    if (!g_rewinding) return g_spawn(cloud, effect, dt, paused);
    int have = 0, want = 0;
    lastList(cloud, &have);
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (const Frame* f = shown(cloud)) want = static_cast<int>(f->points.size());
    }
    reinterpret_cast<Request>(g_game + kRequest)(cloud + kList, std::max(want - have, 0));
}

void onUpdate(uint8_t* cloud, void* effect, void* scratch, float dt) {
    if (vice_scene::blocked()) return g_update(cloud, effect, scratch, dt);
    if (!g_rewinding) {
        record(cloud);
        return g_update(cloud, effect, scratch, dt);
    }
    int have = 0;
    lastList(cloud, &have);
    const int room = have + at<int>(cloud, kList + 0x18);
    {
        std::lock_guard<std::mutex> lock(g_lock);
        const Frame* f = shown(cloud);
        if (!f) return;
        const int count = std::min(room, static_cast<int>(f->points.size()));
        g_restored += count;
        g_clipped += static_cast<int>(f->points.size()) - count;
        for (int i = 0; i < count; i++) reinterpret_cast<Append>(g_game + kAppend)(cloud + kList, &f->points[i]);
    }
    if (!at<void*>(cloud, kRule)) return;
    int count = 0;
    Point* points = listOf(cloud, kThisList, &count);
    for (int i = 0; i < count; i += kChunk) {
        Points some{points + i, std::min(count - i, kChunk)};
        reinterpret_cast<Modules>(g_game + kModules)(at<void*>(cloud, kRule), effect, cloud, scratch, 0.0f, &some, 0, true);
    }
}

void onBirth(uint8_t* cloud, void* effect, void* scratch, float dt) {
    if (!g_rewinding) return g_birth(cloud, effect, scratch, dt);
    reinterpret_cast<Fill>(g_game + kFill)(cloud + kList);  // the room left over holds "no particle"
    {
        std::lock_guard<std::mutex> lock(g_lock);
        uint32_t first = ~0u, last = 0;
        if (const Frame* f = shown(cloud)) {
            for (const Point& p : f->points) {
                const uint32_t id = *reinterpret_cast<const uint32_t*>(p.raw + kId);
                if (id != ~0u) first = std::min(first, id), last = std::max(last, id);
            }
        }
        const int which = at<int>(g_game, kThisList);
        at<uint32_t>(cloud, kFirstId + which * 4) = first;
        at<uint32_t>(cloud, kLastId + which * 4) = last;
    }
    // The game ends a cloud's frame like this: left out, the cloud is not drawn.
    if (!at<uint8_t>(effect, kHidden) && at<void*>(cloud, kRule))
        reinterpret_cast<void (*)(void*, void*, uint8_t*, void*)>(g_game + kDraw)(at<void*>(cloud, kRule), effect, cloud, cloud + kBox);
    if (at<float>(cloud, kBox) > at<float>(cloud, kBox + sizeof(Corner))) at<Corner>(cloud, kBox) = at<Corner>(cloud, kBox + sizeof(Corner)) = at<Corner>(cloud, kPlace);
    reinterpret_cast<EffectCall>(g_game + kSee)(cloud);
    reinterpret_cast<EffectCall>(g_game + kShow)(cloud);
}

template <class F> bool hook(HMODULE module, size_t rva, F detour, F* original, const char* bytes) {
    if (hookInstall(module, g_game + rva, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original), bytes, 12) > 0) return true;
    char line[80];
    snprintf(line, sizeof(line), "Rewind: smoke, no hook on game+0x%zX", rva);
    logLine(line);
    return false;
}

}  // namespace

bool install(HMODULE module) {
    if (getGameVersion() != 1794606036) return false;
    size_t size = 0;
    g_game = static_cast<uint8_t*>(getGameImage(&size));
    return g_game && !memcmp(g_game + kShow, "\x48\x8b\x05\xd9\xe0\x81\x05\x0f", 8) &&
           !memcmp(g_game + kDraw, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53", 12) && !memcmp(g_game + kSee, "\x48\x83\xec\x48\x48\x83\x3d", 7) &&
           !memcmp(g_game + kModules, "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\x48\x81", 12) && hook(module, kSpawn, &onSpawn, &g_spawn, "\x56\x48\x83\xec\x20\x48\x89\xce\x45\x84\xc9\x75") &&
           hook(module, kUpdate, &onUpdate, &g_update, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53") &&
           hook(module, kBirth, &onBirth, &g_birth, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53") &&
           hook(module, kEffect, &onEffect, &g_effect, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53") &&
           hook(module, kDestroy, &onDestroy, &g_destroy, "\x56\x48\x83\xec\x40\x31\xc0\x48\x89\xce\x48\x89") &&
           hook(module, kMake, &onMake, &g_make, "\x56\x57\x53\x48\x83\xec\x20\x48\x85\xc9\x0f\x84");
}

void clock(double now) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (!g_rewinding) {
        // Drop stale effect records no longer updated and not held, so pool-pressure counts stay accurate.
        for (auto it = g_effects.begin(); it != g_effects.end();) {
            if (g_held.find(it->first) == g_held.end() && ((it->second.frames.empty() && !it->second.undone) || it->second.lastSeen < now - kHistory))
                it = g_effects.erase(it);
            else ++it;
        }
        trimHeldLocked();
    }
    int heldActive = 0;
    for (const auto& [ptr, h] : g_held)
        if (!h.evict) heldActive++;
    g_last = {g_emitters.exchange(0), g_points.exchange(0), g_gpu.exchange(0), static_cast<int>(g_clouds.size()), g_bytes,
              g_restored.exchange(0), g_clipped.exchange(0), g_worst, effectsInUse(), heldActive, g_evicted.exchange(0)};
    g_now = now;
    if (g_rewinding) return;
    for (auto it = g_clouds.begin(); it != g_clouds.end();) {  // clouds the game stopped updating
        if (it->second.frames.empty() || it->second.frames.back().t < now - kHistory) {
            for (Frame& f : it->second.frames) drop(f);
            it = g_clouds.erase(it);
        } else ++it;
    }
}

void rewindTo(double t) {
    g_target = t;
    g_rewinding = true;
}

void resume() {
    if (!g_rewinding) return;
    std::lock_guard<std::mutex> lock(g_lock);
    for (auto& [cloud, c] : g_clouds) {
        while (!c.frames.empty() && c.frames.back().t > g_target) {
            drop(c.frames.back());
            c.frames.pop_back();
        }
    }
    for (auto& [effect, e] : g_effects) {
        const bool known = !e.frames.empty();
        // Put back to playing, an effect whose owner had stopped it would play for ever, and keep one of the 512 slots.
        if (e.ended && e.endAt < 0 && known) {
            const auto stopped = std::find_if(e.frames.begin(), e.frames.end(), [](const EffectFrame& f) { return f.t > g_target && f.state[kPhase - 0x2A0 + 0x100] >= 2; });
            e.endAt = stopped == e.frames.end() ? e.frames.back().t : stopped->t;
        }
        e.ended = false;
        e.shown = -1;
        while (!e.frames.empty() && e.frames.back().t > g_target) e.frames.pop_back();
        e.doomed = known && e.frames.empty();
        if (e.doomed) e.undone = true, e.lastSeen = g_target;
    }
    for (auto it = g_held.begin(); it != g_held.end();) {
        if (it->second.since > g_target) it = g_held.erase(it);  // alive again
        else {
            it->second.evict = false;
            ++it;
        }
    }
    g_now = g_target.load();
    g_rewinding = false;
}

void clear() {
    std::lock_guard<std::mutex> lock(g_lock);
    g_clouds.clear();
    g_effects.clear();
    for (auto& [effect, h] : g_held) h.since = -kHistory * 2, h.evict = true;  // let the game destroy them
    g_bytes = 0;
}

Stats stats() {
    std::lock_guard<std::mutex> lock(g_lock);
    return g_last;
}

}  // namespace particles
