#include "main.h"
#include "natives.h"

#include "world.h"
#include "scene_guard.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace world {
namespace {

// Addresses in game build 1.0.2.1; the pools' layout is in ViceHook's src/spawn.cpp.
constexpr size_t kPedPool = 0xABB6918, kVehiclePool = 0xABBE8C8, kObjectPool = 0xABBE2E8;
// Script-handle extension pool allocated by 0xD3BB00 (called from kHandleOf when mode == 2).
constexpr size_t kHandlePool = 0x98F84A0, kHandlePoolRef = 0xD3BB32;
// Live projectile pool read by 0x2568940 (GET_PROJECTILE_OF_PROJECTILE_TYPE_WITHIN_DISTANCE).
constexpr size_t kProjectilePool = 0x99AAF70, kProjectilePoolRef = 0x256896E;
// Live bullet array read by 0x253D000 (CBulletManager::IsBulletInArea) and freed via 0x1206FC0 (CBullet::~CBullet).
constexpr size_t kBulletCount = 0x95874F8, kBulletList = 0x95871D8, kBulletRef = 0x253D017, kBulletDtor = 0x1206FC0;
constexpr size_t kAttachOf = 0x4DE6250, kHandleOf = 0x2A6520, kPlaceOf = 0x3501B0;
// kEntityOf: any entity from its handle. The one next to the bone natives, 0x526E340, only knows peds.
constexpr size_t kEntityOf = 0x4372D0, kTrainOf = 0x5EF460, kWheelComp = 0x515D910, kVehicleType = 0xFA, kSpeeds = 0x1A4;
constexpr size_t kEngineOf = 0x50572A0, kDriveableOf = 0xF7490;
// Why a vehicle can't be driven: a bit each, those about to be noted (0xDAFA90 does), the first one, and whether it counts them.
constexpr size_t kReasons = 0xF74, kReasonsToCome = 0xF78, kFirstReason = 0xF7C, kReasonsKept = 0xF80;
constexpr uint32_t kNoStart = 0x5FF, kEngineReasons = 0xC, kNoReason = 0xB;
// In the engine component: tanks (0x14 each: capacity, level) and engines (0x120 each). 0x479BEB0 sets an engine's dead flag
// when its damage is full, and clears it on a later update; 0xE8C730 refuses a start while all are dead or the tanks empty.
constexpr size_t kTankCount = 0xC4, kTanks = 0xC8, kTankSize = 0x14, kEngineCount = 0xEC, kEngines = 0xF0, kEngineSize = 0x120, kEngineDead = 0xED;
constexpr size_t kObjPhysComp = 0x4DD11E0, kResolveRef = 0x4DE7C70;
constexpr size_t kFixFrag = 0x2BF83F0, kFragSkeleton = 0x51E6CF0, kResetSkeleton = 0x12F6B30;
// An entity shows when nothing hides it. What hides it (2: the scripts, others: breaking, cutscenes...) are the clear bits of a
// mask in an extension that is only there meanwhile; the setter is virtual: (entity, reason, visible, networked).
constexpr size_t kExtensionsOf = 0x4E3BFA0, kFindExtension = 0x4E8F430, kHiddenId = 0x92AB4D4, kHiddenMask = 0x8, kSetVisible = 0x1E0;
constexpr size_t kMaskRead = 0xB19CD9;
// Object flags (+0xB0): made of parts, and no longer drawn as it was made (since a hit moved its bones).
constexpr uint32_t kPosed = 0x01000010;
constexpr uint32_t kNoRef = 0x1FFFFu;
constexpr size_t kWheelCountOff = 0x94, kWheelArrayOff = 0x98;
constexpr size_t kWheelSpeedOff = 0x14, kWheelSpinOff = 0x1280;
struct Pool {
    uint8_t* items;
    uint32_t stride, capacity, used, reserved;
    uint64_t pages, freeHead;
    uint32_t* slots;
    uint32_t mask;
};
constexpr int kFind = 0, kMake = 2, kMadePerCall = 24;
constexpr int kFallbackMostMade = 400;  // only used if kHandlePool can't be read
constexpr uint32_t kMinFreeHandles = 128;
int g_made = 0;

using BulletDtor = void (*)(uint8_t*);
BulletDtor g_bulletDtor = nullptr;
std::mutex g_bulletLock;
std::vector<BulletSeg> g_capturedBullets;

static int extractBulletSegs(uint8_t* b, BulletSeg* out, int cap) {
    __try {
        if (!b) return 0;
        int segs = *reinterpret_cast<int*>(b + 0x1F0);
        if (segs <= 0) return 0;
        if (segs > 16) segs = 16;
        int found = 0;
        for (int r = 0; r < segs && found < cap; r++) {
            uint8_t* seg = *reinterpret_cast<uint8_t**>(b + 0x170 + static_cast<size_t>(r) * 8);
            if (!seg) continue;
            const float* e = reinterpret_cast<const float*>(seg);
            const float* s = reinterpret_cast<const float*>(seg + 0x10);
            if (!std::isfinite(s[0]) || !std::isfinite(s[1]) || !std::isfinite(s[2]) ||
                !std::isfinite(e[0]) || !std::isfinite(e[1]) || !std::isfinite(e[2]))
                continue;
            const float sx = e[0] - s[0], sy = e[1] - s[1], sz = e[2] - s[2];
            const float lenSq = sx * sx + sy * sy + sz * sz;
            if (lenSq < 0.01f || lenSq > 500.0f * 500.0f) continue;
            const uintptr_t key = reinterpret_cast<uintptr_t>(b) ^ (static_cast<uintptr_t>(r) * 0x9E3779B9ull);
            out[found++] = {key, Vector3{s[0], s[1], s[2]}, Vector3{e[0], e[1], e[2]}};
        }
        return found;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static void onBulletDtor(uint8_t* b) {
    if (vice_scene::blocked()) return g_bulletDtor(b);
    BulletSeg tmp[16];
    const int n = extractBulletSegs(b, tmp, 16);
    if (n > 0) {
        std::lock_guard<std::mutex> lock(g_bulletLock);
        if (!vice_scene::blocked() && g_capturedBullets.size() < 256)
            g_capturedBullets.insert(g_capturedBullets.end(), tmp, tmp + n);
    }
    g_bulletDtor(b);
}

bool readPoolAt(uint8_t* game, size_t rva, Pool* p) {
    uint8_t* at = nullptr;
    return memRead(game + rva, &at, 8) && at && memRead(at, p, sizeof(*p)) && p->items && p->slots &&
           p->stride >= 0x10 && p->stride <= 0x4000 && p->capacity > 0 && p->capacity <= 65536 && p->mask && p->used <= p->capacity;
}

bool readPool(uint8_t* game, int kind, Pool* p) {
    return readPoolAt(game, kind == VH_WORLD_PEDS ? kPedPool : kind == VH_WORLD_VEHICLES ? kVehiclePool : kObjectPool, p);
}

bool readHandlePool(uint8_t* game, Pool* p) {
    if (!game || memcmp(game + kHandlePoolRef, "\x48\x8b\x0d\x67\xc9\xbb\x08", 7)) return false;
    return readPoolAt(game, kHandlePool, p);
}

// Budget of new script handles we may safely allocate right now without crowding the game's handle pool.
int makeAllowance(uint8_t* game) {
    Pool hp{};
    if (readHandlePool(game, &hp)) {
        const uint32_t reserve = std::max(kMinFreeHandles, hp.capacity / 4);
        if (hp.used + reserve >= hp.capacity) return 0;
        const uint32_t avail = hp.capacity - reserve - hp.used;
        return static_cast<int>(std::min<uint32_t>(avail, kMadePerCall));
    }
    return g_made < kFallbackMostMade ? std::min(kMadePerCall, kFallbackMostMade - g_made) : 0;
}

bool placeOf(uint8_t* game, uint8_t* item, int kind, const Vector3& here, float radiusSq, float* distSq) {
    __try {
        if (kind == VH_WORLD_PEDS && item[0x30] != 3) return false;
        alignas(16) float place[4] = {};
        reinterpret_cast<void (*)(void*, float*, int)>(game + kPlaceOf)(item, place, 1);
        const float x = place[0] - here.x, y = place[1] - here.y, z = place[2] - here.z;
        const float d2 = x * x + y * y + z * z;
        if (!(d2 <= radiusSq)) return false;
        *distSq = d2;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool handleOf(uint8_t* game, uint8_t* item, int mode, Entity* out) {
    __try {
        alignas(16) uint64_t h[2] = {};
        reinterpret_cast<void (*)(void*, uint64_t*, int)>(game + kHandleOf)(item, h, mode);
        if (!h[0] || !h[1] || h[0] == ~0ull || h[1] == ~0ull) return false;
        out->a = h[0], out->b = h[1];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool one(uint8_t* game, uint8_t* item, int kind, const Vector3& here, float radius, bool mayMake, Entity* out, bool* made) {
    float d2 = 0;
    if (!placeOf(game, item, kind, here, radius * radius, &d2)) return false;
    if (handleOf(game, item, kFind, out)) {
        *made = false;
        return true;
    }
    if (mayMake && handleOf(game, item, kMake, out)) {
        *made = true;
        return true;
    }
    return false;
}

bool flagsOf(const Pool& pool, uint32_t i, uint32_t* flags) {
    __try {
        *flags = pool.slots[i];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

int around(int kind, const Vector3& here, float radius, Near* out, int cap) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return -1;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || memcmp(game + kHandleOf, "\x41\x56\x56\x57\x53\x48\x83\xec\x38", 9)) return -1;
    Pool pool{};
    if (!readPool(game, kind, &pool)) return -1;
    const float radiusSq = radius * radius;
    const int allowance = kind == VH_WORLD_VEHICLES ? makeAllowance(game) : 0;
    struct Pending { uint8_t* item; float distSq; };
    std::vector<Pending> pending;
    if (allowance > 0) pending.reserve(64);
    int found = 0;
    for (uint32_t i = 0; i < pool.capacity && found < cap; i++) {
        uint32_t flags = 0;
        if (!flagsOf(pool, i, &flags)) return -1;
        if ((flags & pool.mask) != pool.mask) continue;
        uint8_t* item = pool.items + static_cast<size_t>(i) * pool.stride;
        float d2 = 0;
        if (!placeOf(game, item, kind, here, radiusSq, &d2)) continue;
        Entity e;
        if (handleOf(game, item, kFind, &e)) {
            out[found++] = {e, d2};
        } else if (allowance > 0) {
            pending.push_back({item, d2});
        }
    }
    if (!pending.empty() && found < cap) {
        const size_t want = std::min<size_t>(pending.size(), static_cast<size_t>(allowance));
        std::partial_sort(pending.begin(), pending.begin() + want, pending.end(),
                          [](const Pending& a, const Pending& b) { return a.distSq < b.distSq; });
        int made = 0;
        for (size_t i = 0; i < want && found < cap && made < allowance; i++) {
            Entity e;
            if (!handleOf(game, pending[i].item, kMake, &e)) continue;
            out[found++] = {e, pending[i].distSq};
            made++, g_made++;
        }
    }
    return found;
}

struct Place {
    uint32_t slot = 0;  // the slot's flags, which change when it is used again
    bool around = false;
    uint16_t broken = 0;
    int16_t groups = -1;
    float x = 0, y = 0, z = 0;
    float mat[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    double born = -1;
    uint8_t* on = nullptr;
    Mount mount{};
};

// Counts both the CObject broken flag (+0xB0 bit 1) and any detached/broken groups in fragCacheEntry (+0x180 == 0xFFFF).
// Catching per-group breaks detects partial sign/fence damage even when the root stump never moves or +0xB0 bit 1 wasn't toggled.
static uint16_t fragBrokenCount(uint8_t* item) {
    __try {
        uint16_t broken = (item[0xB0] & 2) ? 1 : 0;
        if (!(item[0xB0] & 0x10)) return broken;
        uint8_t* fragInst = *reinterpret_cast<uint8_t**>(item + 0x38);
        if (!fragInst) return broken;
        uint8_t* cache = *reinterpret_cast<uint8_t**>(fragInst + 0x170);
        if (!cache) return broken;
        uint8_t* typePhys = *reinterpret_cast<uint8_t**>(fragInst + 0x1A8);
        const int16_t totalGroups = typePhys ? *reinterpret_cast<const int16_t*>(typePhys + 0x34) : 0;
        const int16_t cacheGroups = *reinterpret_cast<const int16_t*>(cache + 0x154);
        const int16_t n = std::min<int16_t>(std::min<int16_t>(totalGroups, cacheGroups), 128);
        if (n <= 0) return broken;
        const uint8_t* groups = *reinterpret_cast<const uint8_t* const*>(cache + 0x158);
        const uint16_t* status = *reinterpret_cast<const uint16_t* const*>(cache + 0x180);
        if (!groups || !status) return broken;
        uint16_t missing = 0;
        for (int16_t i = 0; i < n; i++) {
            const int16_t child = *reinterpret_cast<const int16_t*>(groups + static_cast<size_t>(i) * 24 + 8);
            if (child < 0 || child >= 512 || status[child] == 0xFFFFu) missing++;
        }
        return static_cast<uint16_t>(broken + missing);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// How many groups of parts it still has, -1 when unknown. A sign knocked off its post has a shorter list, none marked missing;
// some things lack a few from the start, so only a drop means anything.
static int16_t fragGroups(uint8_t* item) {
    __try {
        if (!(item[0xB0] & 0x10)) return -1;
        uint8_t* fragInst = *reinterpret_cast<uint8_t**>(item + 0x38);
        uint8_t* cache = fragInst ? *reinterpret_cast<uint8_t**>(fragInst + 0x170) : nullptr;
        return cache ? *reinterpret_cast<const int16_t*>(cache + 0x154) : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

static bool hasFragFixFns(uint8_t* game);

// Is it bent on its foot (a phone booth, a sign), away from the pose it was made in? Nothing is missing then. Read as kResetSkeleton
// does: the skeleton's N bones (+0x1D8) hold 48 bytes each, then as much again, then which bone each of its models' bones is.
static bool bentIn(uint8_t* game, uint8_t* item) {
    __try {
        if ((*reinterpret_cast<uint32_t*>(item + 0xB0) & kPosed) != kPosed) return false;
        uint8_t* skel = reinterpret_cast<uint8_t* (*)(void*)>(game + kFragSkeleton)(item);
        if (!skel) return false;
        const int models = *reinterpret_cast<int*>(skel + 0x14), bones = *reinterpret_cast<int*>(skel + 0x1D8);
        const uint8_t* now = *reinterpret_cast<uint8_t**>(skel);
        if (!now || models <= 0 || models > 8 || bones <= 0 || bones > 128) return false;
        const int16_t* which = reinterpret_cast<const int16_t*>(now + static_cast<size_t>(bones) * 96 + 0x30);
        for (int i = 0; i < models; i++) {
            const uint8_t* model = *reinterpret_cast<uint8_t**>(skel + 0x18 + static_cast<size_t>(i) * 8);
            const int count = *reinterpret_cast<const uint16_t*>(model + 0x6C);
            const uint8_t* made = *reinterpret_cast<uint8_t* const*>(model + 0x28);
            for (int k = 0; k < count; k++, which++, made += 0x50) {
                if (*which < 0 || *which >= bones) continue;
                const float *a = reinterpret_cast<const float*>(now + *which * 48), *b = reinterpret_cast<const float*>(made);
                for (int c = 0; c < 12; c++) if (std::fabs(a[c] - b[c]) > 0.03f) return true;
            }
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bent(uint8_t* game, uint8_t* item) {
    static const bool known = hasFragFixFns(game);
    return known && bentIn(game, item);
}

// Where the object in ITEM is (world pos + 3x4 orientation basis), if it is a loose one near HERE,
// its exact broken-part count, and whether it is an engine-spawned broken fragment piece (+0x101 & 0x40).
static bool looseAt(uint8_t* game, uint8_t* item, const Vector3& here, float radius, float* place, float* mat, uint16_t* broken, bool* isFrag) {
    __try {
        if (item[0x30] != 4) return false;
        reinterpret_cast<void (*)(void*, float*, int)>(game + kPlaceOf)(item, place, 1);
        const float x = place[0] - here.x, y = place[1] - here.y, z = place[2] - here.z;
        if (!(x * x + y * y + z * z <= radius * radius)) return false;
        memcpy(mat, item + 0x40, 48);
        *broken = fragBrokenCount(item) + bent(game, item);
        *isFrag = (item[0x101] & 0x40) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool hasFragRefFns(uint8_t* game) {
    return !memcmp(game + kObjPhysComp, "\x89\xc8\x25\x00\x00\x3e\x00\x3d\x00\x00\x08\x00", 12) &&
           !memcmp(game + kResolveRef, "\x89\xca\x81\xe2\xff\xff\x01\x00\x81\xfa\xff\xff", 12);
}

static bool hasFragFixFns(uint8_t* game) {
    return !memcmp(game + kFixFrag, "\x56\x48\x83\xec\x20\x48\x89\xce\xe8\xf3\xd4\x22", 12) &&
           !memcmp(game + kFragSkeleton, "\x56\x48\x83\xec\x20\x48\x89\xce\xe8\xf3\xeb\xc3", 12) &&
           !memcmp(game + kResetSkeleton, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x63\x41", 12);
}

// Exact root parent entity of a broken fragment piece (written by CObject::InitBrokenFragment 0x38D8310 -> 0x2076C50 into C0A+0x27C).
static uint8_t* fragParentOf(uint8_t* game, uint8_t* item, bool canResolve, uint32_t* outRef) {
    *outRef = kNoRef;
    if (!canResolve) return nullptr;
    __try {
        uint8_t* c0a = reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kObjPhysComp)(*reinterpret_cast<uint32_t*>(item + 0x9C));
        if (!c0a) return nullptr;
        const uint32_t ref = *reinterpret_cast<const uint32_t*>(c0a + 0x27C);
        if ((ref & kNoRef) == kNoRef) return nullptr;
        *outRef = ref;
        return reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kResolveRef)(ref);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *outRef = kNoRef;
        return nullptr;
    }
}

static uint8_t entityTypeOf(uint8_t* ent) {
    __try {
        return ent ? ent[0x30] : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Does ITEM hang on something? ON: what (vehicle, ped or object). For peds, reads the exact bone index and local
// offset/quaternion from the attachment component (+0xC0/+0xD0/+0xE0); for vehicles/objects, uses parent/child matrices.
static bool attached(uint8_t* game, uint8_t* item, uint8_t** on, Mount* mount) {
    __try {
        auto* c = reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kAttachOf)(*reinterpret_cast<uint32_t*>(item + 0x9C));
        if (!c || !c[0x14C]) return false;
        auto* holder = *reinterpret_cast<uint8_t**>(c + 0x10);
        if (!holder || (holder[0x30] != 2 && holder[0x30] != 3 && holder[0x30] != 4)) return true;
        *on = holder;
        if (holder[0x30] == 3) {
            mount->bone = *reinterpret_cast<const int32_t*>(c + 0xC0);
            const auto* p = reinterpret_cast<const float*>(c + 0xD0);
            const auto* q = reinterpret_cast<const float*>(c + 0xE0);
            mount->pos = Vector3{p[0], p[1], p[2]};
            mount->rot = eulerFromQuat(q);
            if (!allFinite(p, 3) || !allFinite(q, 4)) *on = nullptr;
        } else {
            alignas(16) float parent[16], child[16];
            memcpy(parent, holder + 0x40, 64);
            memcpy(child, item + 0x40, 64);
            *mount = relative(parent, child);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *on = nullptr;
        return true;
    }
}

// Scene time doesn't advance the script clock. Drop these samples explicitly,
// otherwise the first post-scene positions look like a sudden collision.
static double lastObjectScan = -1;
static std::vector<Place> objectPositions;
int movedObjects(const Vector3& here, float radius, double clock, Moved* out, int cap) {
    auto& looked = lastObjectScan;
    auto& last = objectPositions;
    size_t size = 0;
    Pool pool{};
    if (getGameVersion() != 1794606036) return 0;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || memcmp(game + kHandleOf, "\x41\x56\x56\x57\x53\x48\x83\xec\x38", 9) || !readPool(game, VH_WORLD_OBJECTS, &pool)) return 0;
    // After a pause or a rewind nobody knows when the new ones came.
    const bool followed = looked >= 0 && clock > looked && clock - looked < 0.5;
    // Where things lay in the undone future is not where they come from.
    if (clock < looked) for (Place& p : last) p.around = false;
    looked = clock;
    last.resize(pool.capacity);
    const bool canResolve = hasFragRefFns(game);
    const int allowance = makeAllowance(game);
    int found = 0, made = 0;
    std::vector<uint8_t*> parentsToEmit;
    for (uint32_t i = 0; i < pool.capacity; i++) {
        uint32_t flags = 0;
        alignas(16) float at[4] = {};
        float mat[12] = {};
        uint8_t* item = pool.items + static_cast<size_t>(i) * pool.stride;
        if (!flagsOf(pool, i, &flags) || (flags & pool.mask) != pool.mask) {
            last[i] = {};
            continue;
        }
        const Place before = last[i];
        uint16_t broken = 0;
        bool isFrag = false;
        const bool around = looseAt(game, item, here, radius, at, mat, &broken, &isFrag);
        Place cur{};
        cur.slot = flags;
        cur.around = around;
        cur.broken = broken;
        cur.groups = around ? fragGroups(item) : -1;
        if (cur.groups < 0 && before.slot == flags) cur.groups = before.groups;  // unknown for a moment while it breaks
        cur.x = at[0], cur.y = at[1], cur.z = at[2];
        memcpy(cur.mat, mat, sizeof(mat));
        cur.born = before.slot == flags ? before.born : (followed ? clock : -1.0);
        last[i] = cur;
        if (!around) continue;
        const bool hangs = attached(game, item, &last[i].on, &last[i].mount);
        if (hangs || found >= cap) continue;

        const bool freshSlot = !before.around || before.slot != flags;
        if (freshSlot) {
            if (!followed) continue;
            // Catch broken-off fragment pieces AND freshly-broken map props on their very first frame
            // (before they fly away or come to rest between polls).
            if (!isFrag && broken == 0) continue;
            bool isNew = false;
            if (!one(game, item, VH_WORLD_OBJECTS, here, radius, made < allowance, &out[found].e, &isNew)) {
                last[i] = before;
                continue;
            }
            out[found].before = Vector3{at[0], at[1], at[2]};
            out[found].beforeRot = eulerFromMatrix(mat);
            out[found].born = isFrag ? clock : -1.0;
            out[found].broken = isFrag ? broken : 0;  // a newborn map prop that broke on impact was intact right before
            out[found].groups = -1;
            out[found].mount = {};
            out[found].isFragment = isFrag;
            out[found].owner = Entity{};
            out[found].ownerRef = kNoRef;
            if (isFrag) {
                uint32_t ownerRef = kNoRef;
                uint8_t* ownerEnt = fragParentOf(game, item, canResolve, &ownerRef);
                out[found].ownerRef = ownerRef;
                const uint8_t otype = entityTypeOf(ownerEnt);
                if (otype == 2 || otype == 4) {
                    if (!handleOf(game, ownerEnt, kFind, &out[found].owner) && otype == 4 && made < allowance) {
                        if (handleOf(game, ownerEnt, kMake, &out[found].owner)) made++, g_made++;
                    }
                    if (otype == 4) parentsToEmit.push_back(ownerEnt);
                }
            }
            found++;
            if (isNew) made++, g_made++;
            continue;
        }

        const float dx = at[0] - before.x, dy = at[1] - before.y, dz = at[2] - before.z;
        const bool posMoved = dx * dx + dy * dy + dz * dz >= 0.015f * 0.015f;
        const bool rotMoved = basisTurned(before.mat, mat);
        const bool brokeMore = broken > before.broken || lostGroups(before.groups, last[i].groups);
        const bool unmounted = before.on != nullptr;
        if (!unmounted && !brokeMore && !posMoved && !rotMoved) continue;
        bool isNew = false;
        if (!one(game, item, VH_WORLD_OBJECTS, here, radius, made < allowance, &out[found].e, &isNew)) {
            last[i] = before;  // no handle to spare this time: still moved next time
            continue;
        }
        out[found].before = Vector3{before.x, before.y, before.z};
        out[found].beforeRot = eulerFromMatrix(before.mat);
        out[found].born = isFrag ? before.born : (before.born >= 0 ? before.born : -1.0);
        out[found].broken = before.broken;
        out[found].groups = before.groups;
        out[found].mount = {};
        out[found].isFragment = isFrag;
        out[found].owner = Entity{};
        out[found].ownerRef = kNoRef;
        if (isFrag) {
            uint32_t ownerRef = kNoRef;
            uint8_t* ownerEnt = fragParentOf(game, item, canResolve, &ownerRef);
            out[found].ownerRef = ownerRef;
            const uint8_t otype = entityTypeOf(ownerEnt);
            if (otype == 2 || otype == 4) {
                if (!handleOf(game, ownerEnt, kFind, &out[found].owner) && otype == 4 && made < allowance) {
                    if (handleOf(game, ownerEnt, kMake, &out[found].owner)) made++, g_made++;
                }
                if (otype == 4) parentsToEmit.push_back(ownerEnt);
            }
        }
        // The handle comes from the slot the holder still has: if it is gone, there is nothing to hang on again.
        if (before.on && followed) {
            bool gotHolder = handleOf(game, before.on, kFind, &out[found].mount.on);
            if (!gotHolder && made < allowance && handleOf(game, before.on, kMake, &out[found].mount.on)) {
                gotHolder = true;
                made++, g_made++;
            }
            if (gotHolder) {
                out[found].mount.bone = before.mount.bone;
                out[found].mount.pos = before.mount.pos, out[found].mount.rot = before.mount.rot;
            }
        }
        found++;
        if (isNew) made++, g_made++;
    }
    // Ensure any stationary CObject parent (e.g., rooted sign stump) whose fragment just broke off is tracked too.
    for (uint8_t* ownerEnt : parentsToEmit) {
        if (found >= cap) break;
        if (ownerEnt < pool.items) continue;
        const size_t diff = static_cast<size_t>(ownerEnt - pool.items);
        if (diff % pool.stride != 0) continue;
        const uint32_t idx = static_cast<uint32_t>(diff / pool.stride);
        if (idx >= pool.capacity) continue;
        uint32_t flags = 0;
        if (!flagsOf(pool, idx, &flags) || (flags & pool.mask) != pool.mask) continue;
        Entity pe{};
        if (!handleOf(game, ownerEnt, kFind, &pe)) {
            if (made >= allowance || !handleOf(game, ownerEnt, kMake, &pe)) continue;
            made++, g_made++;
        }
        bool dup = false;
        for (int k = 0; k < found; k++) if (out[k].e == pe) { dup = true; break; }
        if (dup) continue;
        alignas(16) float at[4] = {};
        float mat[12] = {};
        uint16_t broken = 0;
        bool isFrag = false;
        if (!looseAt(game, ownerEnt, here, radius * 1.5f, at, mat, &broken, &isFrag)) continue;
        const bool haveLast = last[idx].around && last[idx].slot == flags;
        out[found].e = pe;
        out[found].before = haveLast ? Vector3{last[idx].x, last[idx].y, last[idx].z} : Vector3{at[0], at[1], at[2]};
        out[found].beforeRot = eulerFromMatrix(haveLast ? last[idx].mat : mat);
        out[found].born = -1.0;
        out[found].broken = 0;  // intact before its piece broke off -> triggers FIX_OBJECT_FRAGMENT on rewind
        out[found].groups = -1;
        out[found].mount = {};
        out[found].isFragment = false;
        out[found].owner = Entity{};
        out[found].ownerRef = kNoRef;
        found++;
    }
    return found;
}

static uint8_t* fragGame() {
    size_t size = 0;
    auto* g = getGameVersion() == 1794606036 ? static_cast<uint8_t*>(getGameImage(&size)) : nullptr;
    return g && !memcmp(g + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13) ? g : nullptr;
}

static int objectBrokenIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        if (!item || item[0x30] != 4) return 0;
        return static_cast<int>(fragBrokenCount(item) + bent(game, item));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static int16_t objectGroupsIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        return item && item[0x30] == 4 ? fragGroups(item) : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int16_t objectGroups(const Entity& e) {
    static uint8_t* game = fragGame();
    return game ? objectGroupsIn(game, &e) : -1;
}

int objectBrokenCount(const Entity& e) {
    static uint8_t* game = fragGame();
    return game ? objectBrokenIn(game, &e) : -1;
}

static void resetSkeletonIn(uint8_t* game, uint8_t* ent) {
    __try {
        uint8_t* skel = reinterpret_cast<uint8_t* (*)(void*)>(game + kFragSkeleton)(ent);
        if (skel) reinterpret_cast<void (*)(void*)>(game + kResetSkeleton)(skel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static void resetObjectSkeletonIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        if (item && item[0x30] == 4) resetSkeletonIn(game, item);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static void showBrokenIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        if (!item || item[0x30] != 4) return;
        void* all = reinterpret_cast<void* (*)(uint8_t*)>(game + kExtensionsOf)(item);
        auto* hidden = reinterpret_cast<uint8_t* (*)(void*, uint32_t)>(game + kFindExtension)(all, *reinterpret_cast<uint32_t*>(game + kHiddenId));
        if (!hidden) return;
        const uint32_t mask = *reinterpret_cast<uint32_t*>(hidden + kHiddenMask);  // the last reason lifted frees the extension
        const auto set = *reinterpret_cast<void (**)(uint8_t*, int, bool, bool)>(*reinterpret_cast<uint8_t**>(item) + kSetVisible);
        for (int reason = 0; reason < 32; reason++)
            if (!(mask >> reason & 1)) set(item, reason, true, false);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void showBroken(const Entity& e) {
    static uint8_t* game = fragGame();
    // Where the setter itself gets the mask: the bytes hold kExtensionsOf, kHiddenId and kFindExtension.
    if (game && !memcmp(game + kMaskRead, "\xe8\xc2\x22\x32\x04\x8b\x15\xf0\x17\x79\x08\x48\x89\xc1\xe8\x44\x57\x37\x04", 19)) showBrokenIn(game, &e);
}

void resetObjectSkeleton(const Entity& e) {
    static uint8_t* game = fragGame();
    if (game && hasFragFixFns(game)) resetObjectSkeletonIn(game, &e);
}

static bool fixEntityByRefIn(uint8_t* game, uint32_t packedRef) {
    __try {
        uint8_t* ent = reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kResolveRef)(packedRef);
        if (!ent || !(ent[0xB0] & 0x10)) return false;
        if (fragBrokenCount(ent) == 0) return false;
        reinterpret_cast<void (*)(void*)>(game + kFixFrag)(ent);
        resetSkeletonIn(game, ent);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool fixEntityByRef(uint32_t packedRef) {
    if ((packedRef & kNoRef) == kNoRef) return false;
    static uint8_t* game = fragGame();
    if (!game || !hasFragRefFns(game) || !hasFragFixFns(game)) return false;
    return fixEntityByRefIn(game, packedRef);
}

static uint8_t* projectileEntity(uint8_t* item) {
    __try {
        const uintptr_t raw = *reinterpret_cast<uintptr_t*>(item + 8) & ~uintptr_t(0xF);
        return reinterpret_cast<uint8_t*>(raw);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int projectiles(const Vector3& here, float radius, Entity* out, int cap) {
    size_t size = 0;
    if (getGameVersion() != 1794606036 || cap <= 0) return 0;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kProjectilePool + 8 || memcmp(game + kHandleOf, "\x41\x56\x56\x57\x53\x48\x83\xec\x38", 9) ||
        memcmp(game + kProjectilePoolRef, "\x48\x8b\x05\xfb\x25\x44\x07\x31\xdb\x48", 10))
        return 0;
    Pool pool{};
    if (!readPoolAt(game, kProjectilePool, &pool)) return 0;
    const float radiusSq = radius * radius;
    const int allowance = makeAllowance(game);
    int found = 0, made = 0;
    for (uint32_t i = 0; i < pool.capacity && found < cap; i++) {
        uint32_t flags = 0;
        if (!flagsOf(pool, i, &flags) || (flags & pool.mask) != pool.mask) continue;
        uint8_t* ent = projectileEntity(pool.items + static_cast<size_t>(i) * pool.stride);
        if (!ent) continue;
        float d2 = 0;
        if (!placeOf(game, ent, VH_WORLD_OBJECTS, here, radiusSq, &d2)) continue;
        Entity e;
        if (handleOf(game, ent, kFind, &e)) {
            out[found++] = e;
        } else if (made < allowance && handleOf(game, ent, kMake, &e)) {
            out[found++] = e;
            made++, g_made++;
        }
    }
    return found;
}

// A piece that breaks off (a lamp post, a sign) first only exists for the physics: 0x166520 only asks for an object once the piece
// is far enough (8*R+1 m, or 2*R+1 m for 3 s) and then enqueues the root via 0x167C10 for 0x167C80. Hooking 0x167C80 alone missed
// pieces that never got enqueued, so hook 0x50225D0 (the per-frame root update called by 0x165F70 right before draining the queue),
// mark 0x20 on any unrequested, unrefused detached piece, and enqueue its root once so the game creates it cleanly with a ticket.
constexpr size_t kPieceUpdate = 0x50225D0, kPieceEnqueue = 0x167C10, kFragMgr = 0x9FE6500;
constexpr size_t kFragMgrQueue = 0x198, kQueueCount = 0x74, kQueueItems = 0x78;
constexpr size_t kPieceFirst = 0x450, kPieceNext = 0x438, kPieceParent = 0x468, kPieceInst = 0x100;
constexpr size_t kPieceTicket = 0x510, kPieceRefused = 0x518, kPieceFlags = 0x51A, kInstEntity = 0x48;
constexpr uint8_t kWantsObject = 0x20, kRefusedFlag = 0x01;
constexpr int kMostPieces = 512;
using PieceUpdate = uint8_t (*)(uint8_t*, float, uint32_t);
static PieceUpdate g_pieceUpdate;
static uint8_t* g_game = nullptr;

static void askForPieces(uint8_t* entry) {
    __try {
        bool want = false;
        auto* piece = *reinterpret_cast<uint8_t**>(entry + kPieceFirst);
        for (int i = 0; piece && i < kMostPieces; i++, piece = *reinterpret_cast<uint8_t**>(piece + kPieceNext)) {
            const auto* inst = *reinterpret_cast<uint8_t**>(piece + kPieceInst);
            const auto* parent = *reinterpret_cast<void* const*>(piece + kPieceParent);
            if (!inst || !parent || *reinterpret_cast<void* const*>(inst + kInstEntity)) continue;
            if (*reinterpret_cast<int*>(piece + kPieceTicket) != -1) continue;
            if ((piece[kPieceRefused] & kRefusedFlag) || (piece[kPieceFlags] & kWantsObject)) continue;
            piece[kPieceFlags] |= kWantsObject;
            want = true;
        }
        if (!want || !g_game) return;
        auto* fragRoot = *reinterpret_cast<uint8_t**>(g_game + kFragMgr);
        auto* mgr = fragRoot ? *reinterpret_cast<uint8_t**>(fragRoot + kFragMgrQueue) : nullptr;
        if (!mgr) return;
        const uint32_t count = *reinterpret_cast<uint32_t*>(mgr + kQueueCount);
        auto** items = *reinterpret_cast<uint8_t***>(mgr + kQueueItems);
        if (items && count <= 4096) {
            for (uint32_t i = 0; i < count; i++)
                if (items[i] == entry) return;
        }
        reinterpret_cast<void (*)(uint8_t*, uint8_t*)>(g_game + kPieceEnqueue)(mgr, entry);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static uint8_t onPieceUpdate(uint8_t* entry, float dt, uint32_t flag) {
    const uint8_t alive = g_pieceUpdate(entry, dt, flag);
    if (alive & 1) askForPieces(entry);
    return alive;
}

// How deep a point of a cloth lies in a zone. The game looks for the axis it is furthest along, finds none when the point is not a
// number, and reads far outside its stack: it crashed there on letting go in a crowd. hookInstall can't read how that function
// starts, so the fault itself is caught, at that one instruction: the point is in no zone, and the function ends.
constexpr size_t kInZoneFault = 0x5068E66, kInZoneEnd = 0x5068BDB;
static std::atomic<int> g_badCloth{0};
static void* g_faults;

static LONG CALLBACK onFault(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || e->ContextRecord->Rip != reinterpret_cast<DWORD64>(g_game + kInZoneFault)) return EXCEPTION_CONTINUE_SEARCH;
    *reinterpret_cast<float*>(e->ContextRecord->R8) = 0;  // how far in: not at all
    e->ContextRecord->Rip = reinterpret_cast<DWORD64>(g_game + kInZoneEnd);
    g_badCloth++;
    return EXCEPTION_CONTINUE_EXECUTION;
}

void uninstall() {
    if (g_faults) RemoveVectoredExceptionHandler(g_faults);
    g_faults = nullptr;
}

int badCloth() { return g_badCloth.exchange(0); }

// How loud a sound is in each of 8 or 12 speakers, from where it comes. The game looks for the side of a box that way: with no
// direction (the sound is right where it is heard from, or nowhere) it finds none, side -1, and reads far outside its stack. It
// crashed there twice in a rewind.
// shortcut: the layouts of 2 and 6 speakers have their own functions, not guarded; do the same if one ever crashes.
constexpr size_t kSpeakers = 0x1B330;
using Speakers = void (*)(void*, const float*);
static Speakers g_speakers;
static std::atomic<int> g_badSounds{0};

static void onSpeakers(void* out, const float* from) {
    if (isDirection(from)) return g_speakers(out, from);
    g_badSounds++;
    alignas(16) static const float ahead[4] = {0, 1, 0, 0};
    g_speakers(out, ahead);
}

int badSounds() { return g_badSounds.exchange(0); }

// A list the game keeps: the first one, then each one's next, back to the list's own end. Read as 0x28E0010 does to find one.
constexpr size_t kEffects = 0xAB76268, kEffectsEnd = 0xAB76270, kEffectNext = 0x108;

int screenEffects(uint32_t* out, int cap) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return 0;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kEffectsEnd) return 0;
    int found = 0;
    __try {
        auto* fx = *reinterpret_cast<uint8_t**>(game + kEffects);
        for (; fx && fx != game + kEffectsEnd && found < cap; fx = *reinterpret_cast<uint8_t**>(fx + kEffectNext)) out[found++] = ***reinterpret_cast<uint32_t***>(fx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return found;
}

// The marks on the ground (burns, blood, bullet holes): the game keeps how many seconds old each is, and takes away at its next
// look those with the lowest bit of their flags set, as REMOVE_DECALS_IN_RANGE (0x1785BF0) does. Those on a car or somebody are left.
constexpr size_t kMarks = 0xA226BF0, kMarkCount = 0xA226BE4, kMark = 0x290, kMarkPlace = 0x70, kMarkClass = 0xC7, kMarkAge = 0xD4, kMarkFlags = 0x25C;
constexpr uint32_t kMostMarks = 4096;
static std::vector<GroundMark> g_marks;

template <class F>
static int eachMark(F f) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return 0;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kMarks) return 0;
    int removed = 0;
    __try {
        const uint32_t count = std::min(*reinterpret_cast<uint32_t*>(game + kMarkCount), kMostMarks);
        for (uint32_t i = 0; i < count; i++) {
            uint8_t* m = game + kMarks + i * kMark;
            if (*reinterpret_cast<void**>(m) || (m[kMarkClass] & 0xFE) == 2 || (m[kMarkFlags] & 1)) continue;
            const auto* p = reinterpret_cast<const float*>(m + kMarkPlace);
            if (f(p[0], p[1], p[2], *reinterpret_cast<const float*>(m + kMarkAge))) m[kMarkFlags] |= 1, removed++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return removed;
}

void rememberMarks(double clock) {
    static GroundMark found[kMostMarks];
    int n = 0;
    eachMark([&](float x, float y, float z, float age) { found[n++] = {x, y, z, clock - age}; return false; });
    g_marks.assign(found, found + n);
}

int undoMarks(double cursor) {
    return eachMark([&](float x, float y, float z, float) { return markUndone(g_marks, x, y, z, cursor); });
}

// What fire blackens is not a mark: a table of 2048, each one's use in a bit and its number in 16. Nothing of the game's takes one
// away by place (REMOVE_DECALS_IN_RANGE does not see them). Those with kBurnOfMap come and go with the map: left alone.
// shortcut: an undone one is sunk under the ground and keeps its place, as every burn does until the game ends; release it properly if 2048 ever run out.
constexpr size_t kBurns = 0xAB4E8A0, kBurnUsed = 0xAB4E8A8, kBurnMade = 0xAB4E8B8, kBurnRoom = 0xAB4E8C0, kBurn = 0x120;
constexpr size_t kBurnPlace = 0x10, kBurnBounds = 0xD0, kBurnFlags = 0xB4;
constexpr uint8_t kBurnOfMap = 0x80;
constexpr uint32_t kMostBurns = 2048;
constexpr float kSunk = -5000;
static Burn g_burns[kMostBurns];

template <class F>
static void eachBurn(F f) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kBurnRoom + 4 || *reinterpret_cast<uint32_t*>(game + kBurnRoom) != kMostBurns) return;
    __try {
        auto* burns = *reinterpret_cast<uint8_t**>(game + kBurns);
        const auto* used = *reinterpret_cast<const uint32_t**>(game + kBurnUsed);
        const auto* made = *reinterpret_cast<const uint16_t**>(game + kBurnMade);
        if (!burns || !used || !made) return;
        for (uint32_t i = 0; i < kMostBurns; i++)
            if (used[i / 32] >> (i % 32) & 1 && !(burns[i * kBurn + kBurnFlags] & kBurnOfMap)) f(burns + i * kBurn, g_burns[i], made[i]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static bool burnsKnown = false;
void clearHistory() {
    lastObjectScan = -1;
    objectPositions.clear();
    g_marks.clear();
    for (auto& burn : g_burns) burn = {};
    burnsKnown = false;
    std::lock_guard<std::mutex> lock(g_bulletLock);
    g_capturedBullets.clear();
}
void watchBurns(double clock) {
    eachBurn([&](uint8_t*, Burn& b, uint16_t made) { seeBurn(b, made, burnsKnown ? clock : -1); });
    burnsKnown = true;
}

int undoBurns(double cursor, const std::vector<Vector3>* around, float radius) {
    int undone = 0;
    eachBurn([&](uint8_t* burn, Burn& b, uint16_t made) {
        auto* p = reinterpret_cast<float*>(burn + kBurnPlace);
        if (p[2] == kSunk || !burnUndone(b, made, cursor)) return;
        bool wanted = !around;
        for (size_t i = 0; around && i < around->size() && !wanted; i++) {
            const float x = p[0] - (*around)[i].x, y = p[1] - (*around)[i].y, z = p[2] - (*around)[i].z;
            wanted = x * x + y * y + z * z <= radius * radius;
        }
        if (!wanted) return;
        p[2] = kSunk;
        reinterpret_cast<float*>(burn + kBurnBounds)[2] = kSunk;
        undone++;
    });
    return undone;
}

// One frame of a stand-in's fade: how far at +4, up to 1, over the seconds at +8. True once over: its caller, 0x5462180, then takes the
// stand-in away and shows the real thing (module 30 of the visibility).
constexpr size_t kStandInFade = 0xA9A070;
std::atomic<bool> g_swapAtOnce{false};
bool (*g_standInFade)(void*, float*) = nullptr;
bool onStandInFade(void* instances, float* fade) {
    if (g_swapAtOnce) fade[1] = 1;
    return g_standInFade(instances, fade);
}

void swapStandInsAtOnce(bool on) { g_swapAtOnce = on; }

bool install(HMODULE module) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return false;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kBulletCount + 8) return false;
    g_game = game;
    // Without this, detached pieces are only recorded once the game decides to turn them into objects.
    if (size > kFragMgr + 8 && !memcmp(game + kPieceEnqueue, "\x56\x57\x48\x83\xec\x28\x44\x8b\x49\x74\x44\x3b", 12)) {
        hookInstall(module, game + kPieceUpdate, reinterpret_cast<void*>(&onPieceUpdate), reinterpret_cast<void**>(&g_pieceUpdate),
                    "\x41\x56\x56\x57\x53\x48\x83\xec\x38\xc5\xf8\x29", 12);
    }
    if (hookInstall(module, game + kStandInFade, reinterpret_cast<void*>(&onStandInFade), reinterpret_cast<void**>(&g_standInFade), "\x41\x56\x56\x57\x53\x48\x83\xec\x68\xc5\x78\x29", 12) <= 0)
        logLine("Rewind: cars made again will be see-through, the game's fade could not be reached");
    if (hookInstall(module, game + kSpeakers, reinterpret_cast<void*>(&onSpeakers), reinterpret_cast<void**>(&g_speakers), "\x56\x57\x53\x48\x81\xec\x20\x01\x00\x00\x48\x8d", 12) <= 0)
        logLine("Rewind: the sound guard is OFF");
    if (!g_faults && !memcmp(game + kInZoneFault, "\xc5\xfa\x10\x5c\x94\x10\xc5\xe2\x5e\x1c\x94\xc5", 12)) g_faults = AddVectoredExceptionHandler(1, &onFault);
    if (!g_faults) logLine("Rewind: the cloth guard is OFF");
    return hookInstall(module, game + kBulletDtor, reinterpret_cast<void*>(&onBulletDtor),
                       reinterpret_cast<void**>(&g_bulletDtor),
                       "\x41\x56\x56\x57\x53\x48\x83\xec\x28\x48\x89\xce", 12) > 0;
}

static int readBulletsGuarded(uint8_t* game, const Vector3& here, float radiusSq, BulletSeg* out, int cap) {
    __try {
        int count = *reinterpret_cast<int*>(game + kBulletCount);
        if (count <= 0) return 0;
        if (count > 256) count = 256;
        uint8_t** list = reinterpret_cast<uint8_t**>(game + kBulletList);
        int found = 0;
        for (int i = 0; i < count && found < cap; i++) {
            BulletSeg tmp[16];
            const int n = extractBulletSegs(list[i], tmp, 16);
            for (int r = 0; r < n && found < cap; r++) {
                const float dx = tmp[r].start.x - here.x, dy = tmp[r].start.y - here.y, dz = tmp[r].start.z - here.z;
                if (dx * dx + dy * dy + dz * dz <= radiusSq) out[found++] = tmp[r];
            }
        }
        return found;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int bullets(const Vector3& here, float radius, BulletSeg* out, int cap) {
    if (cap <= 0) return 0;
    const float radiusSq = radius * radius;
    int found = 0;
    {
        std::vector<BulletSeg> drained;
        {
            std::lock_guard<std::mutex> lock(g_bulletLock);
            drained.swap(g_capturedBullets);
        }
        for (const BulletSeg& seg : drained) {
            if (found >= cap) break;
            const float dx = seg.start.x - here.x, dy = seg.start.y - here.y, dz = seg.start.z - here.z;
            if (dx * dx + dy * dy + dz * dz <= radiusSq) out[found++] = seg;
        }
    }
    size_t size = 0;
    if (getGameVersion() != 1794606036 || found >= cap) return found;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    if (!game || size <= kBulletCount + 8 || memcmp(game + kBulletRef, "\x48\x63\x05\xda\xa4\x04\x07\x48\x85\xc0", 10))
        return found;
    return found + readBulletsGuarded(game, here, radiusSq, out + found, cap - found);
}

static uint8_t* railGame() {
    size_t size = 0;
    auto* g = getGameVersion() == 1794606036 ? static_cast<uint8_t*>(getGameImage(&size)) : nullptr;
    return g && !memcmp(g + kTrainOf, "\x89\xc8\x25\x00\x00\x3e\x00\x3d", 8) && !memcmp(g + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13) ? g : nullptr;
}

static float* railSpeedIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        if (!item || item[0x30] != 2 || item[kVehicleType] < 12 || item[kVehicleType] > 14) return nullptr;  // engine, carriage, tram
        auto* train = reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kTrainOf)(*reinterpret_cast<uint32_t*>(item + 0x9C));
        return train ? reinterpret_cast<float*>(train + kSpeeds) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

float* railSpeed(const Entity& e) {
    static uint8_t* game = railGame();
    return game ? railSpeedIn(game, &e) : nullptr;
}

static uint8_t* engineCompOf(uint8_t* game, const Entity* e) {
    auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
    if (!item || item[0x30] != 2) return nullptr;
    return reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kEngineOf)(*reinterpret_cast<uint32_t*>(item + 0x9C));
}

static float fuelIn(uint8_t* game, const Entity* e) {
    __try {
        uint8_t* c = engineCompOf(game, e);
        if (!c) return -1;
        const uint32_t n = *reinterpret_cast<uint32_t*>(c + kTankCount);
        const uint8_t* tanks = *reinterpret_cast<uint8_t**>(c + kTanks);
        if (!n || n > 8 || !tanks) return -1;
        float sum = 0;
        for (uint32_t i = 0; i < n; i++) sum += *reinterpret_cast<const float*>(tanks + i * kTankSize + 4);
        return std::isfinite(sum) ? sum : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

static void mendEngineIn(uint8_t* game, const Entity* e, float fuel) {
    __try {
        uint8_t* c = engineCompOf(game, e);
        if (!c) return;
        const uint32_t engines = *reinterpret_cast<uint32_t*>(c + kEngineCount), tanks = *reinterpret_cast<uint32_t*>(c + kTankCount);
        uint8_t* engine = *reinterpret_cast<uint8_t**>(c + kEngines);
        uint8_t* tank = *reinterpret_cast<uint8_t**>(c + kTanks);
        if (engine && engines <= 8) for (uint32_t i = 0; i < engines; i++) engine[i * kEngineSize + kEngineDead] = 0;
        if (!tank || tanks > 8) return;
        float missing = fuel - fuelIn(game, e);
        for (uint32_t i = 0; i < tanks && missing > 0; i++) {
            float* t = reinterpret_cast<float*>(tank + i * kTankSize);
            const float add = std::min(missing, t[0] - t[1]);
            if (add > 0) t[1] += add, missing -= add;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static bool engineIn(uint8_t* game, const Entity* e) {
    __try {
        const uint8_t* engine = engineCompOf(game, e);
        return engine && engine[0x10] & (4 | 8);  // 4 is there whenever it is on (seen in game)
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool driveableIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        return item && item[0x30] == 2 && reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kDriveableOf)(*reinterpret_cast<uint32_t*>(item + 0x9C));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static uint8_t* engineGame() {
    size_t size = 0;
    auto* g = getGameVersion() == 1794606036 ? static_cast<uint8_t*>(getGameImage(&size)) : nullptr;
    return g && !memcmp(g + kEngineOf, "\x89\xc8\x25\x00\x00\x3e\x00\x3d\x00\x00\x04\x00", 12) &&
                   !memcmp(g + kDriveableOf, "\xb8\x11\x05\x00\x00", 5) &&
                   !memcmp(g + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13)
               ? g
               : nullptr;
}

bool engineOn(const Entity& e) {
    static uint8_t* game = engineGame();
    return game && engineIn(game, &e);
}

// A vehicle's lights are up to 64 groups, each with a name: a bit each at +0x20 for those that are on, at +0x28 for those held so.
constexpr size_t kLightsOf = 0x4E9DBE0, kLightGroup = 0x6BEE0, kSetLights = 0x6C4F0, kGroupsOn = 0x20, kGroupCount = 0x6C;
constexpr uint64_t kHeadlights = 0xE3A0BAC9C6A2C4F2;

static uint8_t* lightsGame() {
    size_t size = 0;
    auto* g = getGameVersion() == 1794606036 ? static_cast<uint8_t*>(getGameImage(&size)) : nullptr;
    if (g && !memcmp(g + kLightsOf, "\x89\xc8\x25\x00\x00\x3e\x00\x3d\x00\x00\x04\x00", 12) && !memcmp(g + kLightGroup, "\x56\x44\x8b\x0d", 4) &&
        !memcmp(g + kSetLights, "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53\x48\x81\xec\x18", 16) &&
        !memcmp(g + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13)) return g;
    logLine("Rewind: the headlights are OFF");
    return nullptr;
}

static uint8_t* lightsIn(uint8_t* game, const Entity* e) {
    auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
    return item && item[0x30] == 2 ? reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kLightsOf)(*reinterpret_cast<uint32_t*>(item + 0x9C)) : nullptr;
}

static bool lightsOnIn(uint8_t* game, const Entity* e) {
    __try {
        const uint8_t* lights = lightsIn(game, e);
        const uint32_t group = reinterpret_cast<uint32_t (*)(uint32_t)>(game + kLightGroup)(static_cast<uint32_t>(kHeadlights));
        return lights && group < 64 && *reinterpret_cast<const uint64_t*>(lights + kGroupsOn) >> group & 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void setLightsIn(uint8_t* game, const Entity* e, bool on, bool keep) {
    __try {
        uint8_t* lights = lightsIn(game, e);
        alignas(16) uint8_t whenDone[0x70] = {};  // a callback: none
        // 4: on behalf of a script, as SET_VEHICLE_LIGHTS, which can only keep them for ever.
        if (lights) reinterpret_cast<void (*)(uint8_t*, const uint64_t*, uint8_t, uint8_t, uint8_t, uint8_t, uint32_t, uint32_t, void*, uint8_t)>(game + kSetLights)(lights, &kHeadlights, 4, on, 1, keep, 0, 0, whenDone, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static uint8_t* const& lightsCode() {
    static uint8_t* game = lightsGame();
    return game;
}

static bool hasLightsIn(uint8_t* game, const Entity* e) {
    __try {
        const uint8_t* lights = lightsIn(game, e);
        return !lights || *reinterpret_cast<const uint32_t*>(lights + kGroupCount);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}
bool hasLights(const Entity& e) { return !lightsCode() || hasLightsIn(lightsCode(), &e); }
std::vector<uint32_t> partsOf(const Entity& car) {
    uint32_t parts[256];
    return {parts, parts + std::clamp(getVehicleParts(car, parts, 256), 0, 256)};
}

void dress(const Entity& made, const std::vector<uint32_t>& parts) {
    for (const ULONGLONG until = GetTickCount64() + 1500; ENTITY::DOES_ENTITY_EXIST(made) && !hasLights(made) && GetTickCount64() < until;) WAIT(0);
    if (parts.empty() || !ENTITY::DOES_ENTITY_EXIST(made)) return;
    const std::vector<uint32_t> has = partsOf(made);
    const auto in = [](const std::vector<uint32_t>& list, uint32_t p) { return std::find(list.begin(), list.end(), p) != list.end(); };
    for (size_t i = 1; i < has.size(); i++) if (!in(parts, has[i])) removeVehiclePart(made, has[i]);
    for (size_t i = 1; i < parts.size(); i++) if (!in(has, parts[i])) addVehiclePart(made, parts[i]);
}

bool lightsOn(const Entity& e) { return lightsCode() && lightsOnIn(lightsCode(), &e); }
void setLights(const Entity& e, bool on, bool keep) { if (lightsCode()) setLightsIn(lightsCode(), &e, on, keep); }

float fuel(const Entity& e) {
    static uint8_t* game = engineGame();
    return game ? fuelIn(game, &e) : -1;
}

// A repair lifts them (0x5B64CC0), but one the crash left to be noted (0xDAFA90) can come back right after it.
static uint32_t liftReasonsIn(uint8_t* game, const Entity* e) {
    __try {
        auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
        uint8_t* c = item && item[0x30] == 2 ? reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kDriveableOf)(*reinterpret_cast<uint32_t*>(item + 0x9C)) : nullptr;
        if (!c || c[kReasonsKept] != 1) return 0;
        *reinterpret_cast<uint32_t*>(c + kReasonsToCome) &= ~kEngineReasons;
        uint32_t& reasons = *reinterpret_cast<uint32_t*>(c + kReasons);
        const uint32_t lifted = reasons & kNoStart;
        if (!lifted) return 0;
        reasons &= ~kNoStart;
        *reinterpret_cast<uint32_t*>(c + kFirstReason) = kNoReason;
        return lifted;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

uint32_t mendEngine(const Entity& e, float fuel) {
    static uint8_t* game = engineGame();
    if (!game) return 0;
    mendEngineIn(game, &e, fuel);
    return liftReasonsIn(game, &e);
}

bool hasDriveable(const Entity& e) {
    static uint8_t* game = engineGame();
    return game && driveableIn(game, &e);
}

static uint8_t* wheelGame() {
    size_t size = 0;
    auto* g = getGameVersion() == 1794606036 ? static_cast<uint8_t*>(getGameImage(&size)) : nullptr;
    return g && !memcmp(g + kWheelComp, "\x89\xc8\x25\x00\x00\x3e\x00\x3d\x00\x00\x04\x00", 12) &&
                   !memcmp(g + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13)
               ? g
               : nullptr;
}

static uint8_t* wheelCompOf(uint8_t* game, const Entity* e) {
    auto* item = reinterpret_cast<uint8_t* (*)(const Entity*)>(game + kEntityOf)(e);
    if (!item || item[0x30] != 2) return nullptr;
    return reinterpret_cast<uint8_t* (*)(uint32_t)>(game + kWheelComp)(*reinterpret_cast<uint32_t*>(item + 0x9C));
}

static int readWheelsGuarded(uint8_t* game, const Entity* e, WheelState* out, int cap) {
    __try {
        uint8_t* wc = wheelCompOf(game, e);
        if (!wc) return 0;
        const int n = *reinterpret_cast<int*>(wc + kWheelCountOff);
        uint8_t** arr = *reinterpret_cast<uint8_t***>(wc + kWheelArrayOff);
        if (n <= 0 || n > 16 || !arr) return 0;
        const int take = std::min(n, cap);
        for (int i = 0; i < take; i++) {
            uint8_t* w = arr[i];
            if (!w) return 0;
            const float spin = *reinterpret_cast<const float*>(w + kWheelSpinOff);
            const float speed = *reinterpret_cast<const float*>(w + kWheelSpeedOff);
            if (!std::isfinite(spin) || !std::isfinite(speed)) return 0;
            out[i] = {spin, speed};
        }
        return take;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static void writeWheelsGuarded(uint8_t* game, const Entity* e, const WheelState* in, int count, bool writeSpeed) {
    __try {
        uint8_t* wc = wheelCompOf(game, e);
        if (!wc) return;
        const int n = *reinterpret_cast<int*>(wc + kWheelCountOff);
        uint8_t** arr = *reinterpret_cast<uint8_t***>(wc + kWheelArrayOff);
        if (n <= 0 || n > 16 || !arr) return;
        const int take = std::min(n, count);
        for (int i = 0; i < take; i++) {
            uint8_t* w = arr[i];
            if (!w) continue;
            *reinterpret_cast<float*>(w + kWheelSpinOff) = in[i].spin;
            if (writeSpeed) *reinterpret_cast<float*>(w + kWheelSpeedOff) = in[i].speed;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

int readWheels(const Entity& e, WheelState* out, int cap) {
    static uint8_t* game = wheelGame();
    return game && out && cap > 0 ? readWheelsGuarded(game, &e, out, cap) : 0;
}

void writeWheels(const Entity& e, const WheelState* in, int count, bool writeSpeed) {
    static uint8_t* game = wheelGame();
    if (game && in && count > 0) writeWheelsGuarded(game, &e, in, count, writeSpeed);
}

bool handlePool(int* used, int* capacity) {
    size_t size = 0;
    if (getGameVersion() != 1794606036) return false;
    auto* game = static_cast<uint8_t*>(getGameImage(&size));
    Pool hp{};
    if (!readHandlePool(game, &hp)) return false;
    if (used) *used = static_cast<int>(hp.used);
    if (capacity) *capacity = static_cast<int>(hp.capacity);
    return true;
}

int handlesMade() { return g_made; }

}  // namespace world
