#include "main.h"

#include "stats.h"
#include "scene_guard.h"
#include "timeline.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

namespace stats {
namespace {

// Build 1.0.2.1 stat store write hooks (from STAT_ID_SET_INT / _FLOAT / _INCREMENT_INT / _FLOAT vtable 0x63F1F80)
// and value readers (0xCA3610 GetInt, 0xAFF980 GetFloat), plus progression/relationship manager global 0xA94B7A8.
constexpr size_t kSetInt = 0x330CC10, kIncInt = 0x330C9C0, kSetFloat = 0x330CD20, kIncFloat = 0x330CAE0;
constexpr size_t kGetInt = 0xCA3610, kGetFloat = 0xAFF980;
constexpr size_t kProgressionGlobal = 0xA94B7A8;
constexpr char kStatPrologue[] = "\x41\x56\x56\x57\x53\x48\x83\xec\x28\x49\x89\xc9";

enum class Op : uint8_t { SetInt, IncInt, SetFloat, IncFloat };

struct Entry {
    double t = 0;
    Op op = Op::SetInt;
    StatId id{};
    int32_t iVal = 0;   // old value for SetInt, delta for IncInt
    float fVal = 0;     // old value for SetFloat, delta for IncFloat
    uint64_t flags = 1;
};

// Keep copies only. The same key may be present in separate tables.
struct ScoreSlot {
    unsigned table = 0;
    uint32_t key = 0;
    int32_t val = 0;
};
struct WorldSnap {
    double t = 0;
    bool hasRel = false;
    double relValue = 0;
    bool hasHeat = false;
    double heatTier = 0;
    std::vector<ScoreSlot> scores;
};

using WriteIntFn = void (*)(const StatId*, const int32_t*, const uint64_t*);
using WriteFloatFn = void (*)(const StatId*, const float*, const uint64_t*);
using ReadIntFn = int32_t (*)(const StatId*);
using ReadFloatFn = float (*)(const StatId*);

uint8_t* g_game = nullptr;
WriteIntFn g_setInt = nullptr, g_incInt = nullptr;
WriteFloatFn g_setFloat = nullptr, g_incFloat = nullptr;
bool g_hasGetInt = false, g_hasGetFloat = false;
std::mutex g_lock;
std::deque<Entry> g_log;
std::deque<WorldSnap> g_world;
std::atomic<double> g_now{0};
std::atomic<bool> g_replaying{false};
char g_result[160]{};

void summarize(const char* scores="missing",const char* relationship="missing",const char* heat="missing") {
    std::snprintf(g_result,sizeof(g_result),
        "score samples %s (read only), relationship %s, heat %s",scores,relationship,heat);
}

// Conservative write policy. Reject unknown units instead of clamping them.
enum class Field { relationship, heat };
const char* fieldName(Field f) { return f==Field::relationship ? "relationship.value" : "police.heat_tier"; }
bool readField(Field f,double& v) {
    if (!gameFieldGet(Entity{},fieldName(f),&v) || !std::isfinite(v) || v<0) return false;
    return f==Field::relationship ? v<=100.0 : v<=6.0 && std::trunc(v)==v;
}
const char* restoreField(Field f,bool known,double target,int& undone) {
    double current=0;
    if (!known || !readField(f,current)) return "missing";
    const double delta=std::fabs(current-target);
    if (delta<=1e-5) return "unchanged";
    // Keep the old relationship deadband and only clear newly acquired heat.
    if ((f==Field::relationship && delta<=0.5) || (f==Field::heat && target!=0.0)) return "different";
    if (!gameFieldSet(Entity{},fieldName(f),target)) return "different";
    if (!readField(f,current)) return "missing";
    if (std::fabs(current-target)>1e-5) return "different";
    ++undone;
    return "confirmed";
}

// No new reads on release. Compare the last two relevant recorded instants.
// Missing, duplicate, invalid or changed identity sets cannot support a claim.
constexpr int kScoreCapacity=64;
const char* compareScores(const std::vector<ScoreSlot>& then,const std::vector<ScoreSlot>& before) {
    if (then.empty() || then.size()!=before.size() || then.size()>=kScoreCapacity) return "missing";
    bool used[kScoreCapacity]{};
    bool different=false;
    for (const auto& slot : then) {
        if (slot.table>=3 || !slot.key || slot.key==UINT32_MAX) return "missing";
        bool found=false;
        for (size_t i=0;i<before.size();++i) {
            if (before[i].table!=slot.table || before[i].key!=slot.key) continue;
            if (found || used[i]) return "missing";
            found=used[i]=true;
            different |= slot.val!=before[i].val;
        }
        if (!found) return "missing";
    }
    return different?"different":"unchanged";
}

bool readOldInt(const StatId* id, int32_t* out) {
    if (!g_game || !g_hasGetInt || !id) return false;
    __try {
        *out = reinterpret_cast<ReadIntFn>(g_game + kGetInt)(id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readOldFloat(const StatId* id, float* out) {
    if (!g_game || !g_hasGetFloat || !id) return false;
    __try {
        *out = reinterpret_cast<ReadFloatFn>(g_game + kGetFloat)(id);
        return std::isfinite(*out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void pushEntry(const Entry& e) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (vice_scene::blocked() || !std::isfinite(e.t) || e.t<0 ||
        !(e.id.a || e.id.b || e.id.c) || (e.op==Op::IncInt && e.iVal==INT32_MIN)) return;
    g_log.push_back(e);
    const double cutoff = e.t - kHistorySeconds - 1.0;
    while (g_log.size() > 4096 || (!g_log.empty() && g_log.front().t < cutoff)) g_log.pop_front();
}

void onSetInt(const StatId* id, const int32_t* val, const uint64_t* flags) {
    if (!g_replaying.load(std::memory_order_acquire) && id && val) {
        int32_t oldVal = 0;
        if (readOldInt(id, &oldVal) && oldVal != *val)
            pushEntry({g_now.load(std::memory_order_relaxed), Op::SetInt, *id, oldVal, 0.0f, flags ? *flags : 1ull});
    }
    g_setInt(id, val, flags);
}

void onIncInt(const StatId* id, const int32_t* delta, const uint64_t* flags) {
    if (!g_replaying.load(std::memory_order_acquire) && id && delta && *delta != 0)
        pushEntry({g_now.load(std::memory_order_relaxed), Op::IncInt, *id, *delta, 0.0f, flags ? *flags : 1ull});
    g_incInt(id, delta, flags);
}

void onSetFloat(const StatId* id, const float* val, const uint64_t* flags) {
    if (!g_replaying.load(std::memory_order_acquire) && id && val && std::isfinite(*val)) {
        float oldVal = 0.0f;
        if (readOldFloat(id, &oldVal) && std::fabs(oldVal - *val) > 1e-6f)
            pushEntry({g_now.load(std::memory_order_relaxed), Op::SetFloat, *id, 0, oldVal, flags ? *flags : 1ull});
    }
    g_setFloat(id, val, flags);
}

void onIncFloat(const StatId* id, const float* delta, const uint64_t* flags) {
    if (!g_replaying.load(std::memory_order_acquire) && id && delta && std::isfinite(*delta) && std::fabs(*delta) > 1e-6f)
        pushEntry({g_now.load(std::memory_order_relaxed), Op::IncFloat, *id, 0, *delta, flags ? *flags : 1ull});
    g_incFloat(id, delta, flags);
}

// Reads the behavior/progression integer score slots from the progression object (0xA94B7A8 -> +0x140 -> +0x30/+0x40/+0x50).
// Each table is an open-addressed hash table of 0x90-byte groups (16 control bytes where 0x80 = empty, then 16 slots of {u32 key, i32 val}).
int readProgressionScoresGuarded(uint8_t* game, ScoreSlot* out, int cap) {
    __try {
        uint8_t* obj = *reinterpret_cast<uint8_t**>(game + kProgressionGlobal);
        if (!obj) return 0;
        uint8_t* sub = *reinterpret_cast<uint8_t**>(obj + 0x140);
        if (!sub) return 0;
        int n = 0;
        unsigned table=0;
        for (size_t off : {size_t(0x28), size_t(0x38), size_t(0x48)}) {
            const unsigned ordinal=table++;
            const uint32_t groups = *reinterpret_cast<uint32_t*>(sub + off);
            uint8_t* base = *reinterpret_cast<uint8_t**>(sub + off + 8);
            if (groups==0) continue;
            if (!base || groups>16) return 0;
            for (uint32_t g = 0; g < groups && n < cap; g++) {
                uint8_t* grp = base + static_cast<size_t>(g) * 0x90;
                for (int i = 0; i < 16 && n < cap; i++) {
                    if (grp[i] == 0x80) continue;
                    if (grp[i] & 0x80) return 0; // Unknown control marker.
                    struct Pair { uint32_t key; int32_t value; } pair;
                    static_assert(sizeof(Pair)==8);
                    std::memcpy(&pair,grp + 0x10 + i * 8,sizeof(pair));
                    out[n++] = {ordinal,pair.key,pair.value};
                }
            }
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

}  // namespace

const char* report(){return g_result[0]?g_result:"no stat comparison";}

#ifdef VICEHOOK_BUILDING
// Offline fixture injects copied values only, never a live table or address.
void testScore(unsigned table,uint32_t key,int32_t score) {
    if (!g_world.empty()) g_world.back().scores.push_back({table,key,score});
}
#endif

bool install(HMODULE module) {
    size_t size = 0;
    if (getGameVersion() != 1794606036 || !(g_game = static_cast<uint8_t*>(getGameImage(&size)))) return false;
    g_hasGetInt = !memcmp(g_game + kGetInt, "\x56\x48\x83\xec\x20", 5);
    g_hasGetFloat = !memcmp(g_game + kGetFloat, "\x56\x48\x83\xec\x20", 5);
    const int h1 = hookInstall(module, g_game + kSetInt, reinterpret_cast<void*>(&onSetInt), reinterpret_cast<void**>(&g_setInt), kStatPrologue, 12);
    const int h2 = hookInstall(module, g_game + kIncInt, reinterpret_cast<void*>(&onIncInt), reinterpret_cast<void**>(&g_incInt), kStatPrologue, 12);
    const int h3 = hookInstall(module, g_game + kSetFloat, reinterpret_cast<void*>(&onSetFloat), reinterpret_cast<void**>(&g_setFloat), kStatPrologue, 12);
    const int h4 = hookInstall(module, g_game + kIncFloat, reinterpret_cast<void*>(&onIncFloat), reinterpret_cast<void**>(&g_incFloat), kStatPrologue, 12);
    return h1 > 0 || h2 > 0 || h3 > 0 || h4 > 0;
}

void clock(double now) { g_now.store(now, std::memory_order_relaxed); }

void recordWorld(double now) {
    if (vice_scene::blocked() || !std::isfinite(now) || now<0) return;
    if (!g_world.empty() && now - g_world.back().t < 0.25) return;
    WorldSnap snap;
    snap.t = now;
    snap.hasRel=readField(Field::relationship,snap.relValue);
    snap.hasHeat=readField(Field::heat,snap.heatTier);
    if (g_game) {
        ScoreSlot buf[kScoreCapacity];
        const int n = readProgressionScoresGuarded(g_game,buf,kScoreCapacity);
        if (n>0 && n<kScoreCapacity) snap.scores.assign(buf,buf+n);
    }
    g_world.push_back(std::move(snap));
    while (!g_world.empty() && g_world.front().t < now - kHistorySeconds - 1.0) g_world.pop_front();
}

void clear() {
    std::lock_guard<std::mutex> lock(g_lock);
    g_log.clear();
    g_world.clear();
    g_result[0]=0;
}

int rewindTo(double cursor) {
    summarize();
    const double start=g_now.load(std::memory_order_relaxed);
    if (vice_scene::blocked() || !std::isfinite(cursor) || cursor<0 ||
        !std::isfinite(start) || start<cursor || start-cursor>kHistorySeconds+0.5) return 0;
    int undone = 0;
    std::vector<Entry> toUndo;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        while (!g_log.empty() && g_log.back().t > cursor) {
            toUndo.push_back(g_log.back());
            g_log.pop_back();
        }
    }
    g_replaying.store(true, std::memory_order_release);
    for (const Entry& e : toUndo) {
        if (e.op == Op::SetInt && g_setInt) {
            g_setInt(&e.id, &e.iVal, &e.flags);
            undone++;
        } else if (e.op == Op::IncInt && g_incInt) {
            const int32_t neg = -e.iVal;
            g_incInt(&e.id, &neg, &e.flags);
            undone++;
        } else if (e.op == Op::SetFloat && g_setFloat) {
            g_setFloat(&e.id, &e.fVal, &e.flags);
            undone++;
        } else if (e.op == Op::IncFloat && g_incFloat) {
            const float neg = -e.fVal;
            g_incFloat(&e.id, &neg, &e.flags);
            undone++;
        }
    }
    g_replaying.store(false, std::memory_order_release);

    const auto& history=g_world;
    auto target=history.rbegin();
    while (target!=history.rend() && target->t>cursor) ++target;
    if (target!=history.rend() && cursor-target->t<=0.5) {
        const auto& before=history.back();
        const char* scores=before.t>cursor && before.t<=start && start-before.t<=0.5
            ? compareScores(target->scores,before.scores) : "missing";
        const char* rel=restoreField(Field::relationship,target->hasRel,target->relValue,undone);
        const char* heat=restoreField(Field::heat,target->hasHeat,target->heatTier,undone);
        summarize(scores,rel,heat);
    }
    while (!g_world.empty() && g_world.back().t>cursor) g_world.pop_back();
    return undone;
}

}  // namespace stats
