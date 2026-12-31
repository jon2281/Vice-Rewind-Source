#include "main.h"

#include "poses.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace poses {
namespace {

// Once a frame for each skeleton the game turns the animation into bones (kPass), then runs secondary expressions /
// hair / cloth controllers (kPostPass). A skeleton's memory (+0) holds, for its N bones (+0x1D8): N local rows
// (against their parent), the root, N object-space rows (against the entity), then for each bone of the model the row
// it is in or -1. A row is a turn (x, y, z, w), a place and a scale, 16 bytes each.
// A vehicle's wheels are turned later still, by kWheels (its wheel component), straight into the skeleton: whatever was
// written there before is lost.
constexpr size_t kWheels = 0x4E2A0D0, kPoseJob = 0x48AB3F0, kCopyJob = 0x48ADB00;
constexpr size_t kClothJob = 0x48B0590, kClothStep = 0x48;  // simulated clothes: trousers, skirts; the seconds to go on by
constexpr float kLongestStep = 1.0f / 30;
// kEntityOf: any entity from its handle. The one next to the bone natives, 0x526E340, only knows peds.
constexpr size_t kPass = 0x4DA5740, kPostPass = 0x4EECDC0, kEntityOf = 0x4372D0, kSkeletonOf = 0x4E258A0;
constexpr size_t kCount = 0x1D8, kParts = 0x14, kPart = 0x18, kPartBones = 0x6C, kRow = 48;
constexpr size_t kOwnBones = 0x1D0, kWornParents = 0x198;
constexpr int kMaxBones = 1024, kMaxParts = 47;
constexpr uint16_t kNoBone = 0xFFFFu;
constexpr float kScalePack = 4096.0f;

using Pass = void (*)(uint8_t*, void*, void*);
using PostPass = void (*)(void*, float, void*);
using Wheels = void (*)(uint8_t*);
using Job = uint8_t (*)(uint8_t*);
// A skeleton of our own in the pose held, for the clothes: worked out once a frame, by whoever asks first.
struct Double {
    alignas(8) uint8_t head[0x1E0];
    std::vector<float> memory;
    std::once_flag once;
    bool ok = false;
};
struct Held {
    std::shared_ptr<const Pose> pose;
    float weight;
    bool ped;
    std::shared_ptr<Double> worn;
};
using Table = std::unordered_map<const uint8_t*, Held>;

uint8_t* g_game;
Pass g_pass;
PostPass g_postPass;
Wheels g_wheels;
Job g_poseJob, g_copyJob, g_clothJob;
std::atomic<float> g_clothSpeed{1}, g_clothGot{0}, g_clothGave{0};
std::atomic<int> g_clothJobs{0}, g_clothSources{0}, g_clothSame{0}, g_clothCopies{0}, g_clothOther{0}, g_clothBytes{0}, g_bodyBytes{0}, g_clothWrong{0}, g_clothMost{0};  // for the log
Table g_next, g_shown;
std::shared_mutex g_lock;
std::atomic<bool> g_any{false};
std::atomic<int> g_passes, g_applied, g_remapped, g_other, g_wheeled, g_followed, g_framed, g_copied;
thread_local uint8_t* t_lastSkeleton = nullptr;

float* locals(uint8_t* skeleton) {
    return reinterpret_cast<float*>(*reinterpret_cast<uint8_t**>(skeleton));
}

float* rows(uint8_t* skeleton, int count) {
    return reinterpret_cast<float*>(*reinterpret_cast<uint8_t**>(skeleton) + (count + 1) * kRow);
}

// Total model bones, per-part ranges and a hash of the exact parts list (pointer + bone count per part).
int readParts(uint8_t* skeleton, PartRef* outParts, int* outPartCount, uint32_t* outPartsHash) {
    int bones = 0, written = 0;
    const int parts = *reinterpret_cast<int*>(skeleton + kParts);
    uint32_t h = 2166136261u ^ static_cast<uint32_t>(parts);
    h *= 16777619u;
    for (int i = 0; i < parts && i < kMaxParts; i++) {
        uint8_t* part = *reinterpret_cast<uint8_t**>(skeleton + kPart + i * 8);
        const uint16_t n = *reinterpret_cast<uint16_t*>(part + kPartBones);
        const uintptr_t p = reinterpret_cast<uintptr_t>(part);
        h = (h ^ static_cast<uint32_t>(p) ^ static_cast<uint32_t>(p >> 32)) * 16777619u;
        h = (h ^ n) * 16777619u;
        if (outParts && bones <= 4096) outParts[written++] = {p, static_cast<uint16_t>(bones), n};
        bones += n;
    }
    if (outPartCount) *outPartCount = written;
    *outPartsHash = h;
    return std::min(bones, 4096);
}

const uint16_t* mapOf(uint8_t* skeleton, int count) {
    return reinterpret_cast<const uint16_t*>(*reinterpret_cast<uint8_t**>(skeleton) + (2 * count + 1) * kRow);
}

uint32_t layoutOf(const uint16_t* map, int bones) {
    uint32_t hash = 2166136261u;
    for (int i = 0; i < bones; i++) hash = (hash ^ map[i]) * 16777619u;
    return hash;
}

int16_t pack(float v) { return static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767)); }
int16_t packScale(float v) { return static_cast<int16_t>(std::lround(std::clamp(v, -7.9f, 7.9f) * kScalePack)); }

bool validRow(const float* row) {
    for (int k = 0; k < 11; k++)
        if (k != 7 && !std::isfinite(row[k])) return false;
    const float q2 = row[0] * row[0] + row[1] * row[1] + row[2] * row[2] + row[3] * row[3];
    if (q2 < 0.25f || q2 > 2.0f) return false;
    if (std::fabs(row[4]) > 100.0f || std::fabs(row[5]) > 100.0f || std::fabs(row[6]) > 100.0f) return false;
    return true;
}

uint8_t* skeletonOf(const Entity& e, bool* ped = nullptr) {
    void* entity = reinterpret_cast<void* (*)(const Entity*)>(g_game + kEntityOf)(&e);
    if (ped) *ped = entity && static_cast<uint8_t*>(entity)[0x30] == 3;
    return entity ? reinterpret_cast<uint8_t* (*)(void*)>(g_game + kSkeletonOf)(entity) : nullptr;
}

// No objects with destructors in here: it has to survive a skeleton that goes away while it is read.
int copyBones(const Entity& e, Bone* outObj, Bone* outLoc, uint16_t* rowToBone, PartRef* outParts, int* outPartCount,
              uint32_t* layout, uint32_t* partsHash) {
    __try {
        uint8_t* skeleton = skeletonOf(e);
        if (!skeleton) return 0;
        const int count = *reinterpret_cast<int*>(skeleton + kCount);
        if (count <= 0 || count > kMaxBones || !*reinterpret_cast<uint8_t**>(skeleton)) return 0;
        const int bones = readParts(skeleton, outParts, outPartCount, partsHash);
        const uint16_t* map = mapOf(skeleton, count);
        *layout = layoutOf(map, bones);
        for (int i = 0; i < count; i++) rowToBone[i] = kNoBone;
        for (int b = 0; b < bones; b++) {
            const uint16_t r = map[b];
            if (r < static_cast<uint16_t>(count)) rowToBone[r] = static_cast<uint16_t>(b);
        }
        const float* obj = rows(skeleton, count);
        const float* loc = locals(skeleton);
        for (int i = 0; i < count; i++, obj += kRow / 4, loc += kRow / 4) {
            // A part just put in a hand can hold garbage for a frame: that bone alone is left to the game.
            if (!validRow(obj) || !validRow(loc)) {
                outObj[i] = outLoc[i] = kUnread;
                continue;
            }
            outObj[i] = {{pack(obj[0]), pack(obj[1]), pack(obj[2]), pack(obj[3])},
                         {obj[4], obj[5], obj[6]},
                         {packScale(obj[8]), packScale(obj[9]), packScale(obj[10])}};
            outLoc[i] = {{pack(loc[0]), pack(loc[1]), pack(loc[2]), pack(loc[3])},
                         {loc[4], loc[5], loc[6]},
                         {packScale(loc[8]), packScale(loc[9]), packScale(loc[10])}};
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

uint8_t* skeletonGuarded(const Entity& e, bool* ped = nullptr) {
    __try {
        return skeletonOf(e, ped);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

inline void blendRow(float* row, const Bone& b, float weight, float w) {
    if (unread(b)) return;
    float dot = 0, length = 0;
    for (int k = 0; k < 4; k++) dot += row[k] * b.q[k];
    const float side = dot < 0 ? -w : w;
    for (int k = 0; k < 4; k++) row[k] = row[k] * (1 - weight) + b.q[k] * side, length += row[k] * row[k];
    length = std::sqrt(length);
    if (length > 0) for (int k = 0; k < 4; k++) row[k] /= length;
    for (int k = 0; k < 3; k++) {
        row[4 + k] += (b.p[k] - row[4 + k]) * weight;
        const float targetScale = b.s[k] / kScalePack;
        row[8 + k] += (targetScale - row[8 + k]) * weight;
    }
}

std::shared_ptr<const std::vector<uint16_t>> cachedBoneIds(uint32_t layout, const uint16_t* rowToBone, int count) {
    static std::unordered_map<uint64_t, std::shared_ptr<const std::vector<uint16_t>>> cache;
    const uint64_t key = (static_cast<uint64_t>(layout) << 16) | static_cast<uint16_t>(count);
    const auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    if (cache.size() >= 512) cache.clear();
    auto ids = std::make_shared<std::vector<uint16_t>>(rowToBone, rowToBone + count);
    cache.emplace(key, ids);
    return ids;
}

std::shared_ptr<const std::vector<PartRef>> cachedParts(uint32_t partsHash, const PartRef* parts, int count) {
    static std::unordered_map<uint64_t, std::shared_ptr<const std::vector<PartRef>>> cache;
    const uint64_t key = (static_cast<uint64_t>(partsHash) << 8) | static_cast<uint8_t>(count);
    const auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    if (cache.size() >= 512) cache.clear();
    auto vec = std::make_shared<std::vector<PartRef>>(parts, parts + count);
    cache.emplace(key, vec);
    return vec;
}

Quat turnOfRow(const float* row) { return {row[0], row[1], row[2], row[3]}; }
Quat back(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
void moveRow(float* row, const Quat& turn, const Quat& q, float x, float y, float z, const float* from) {
    const Quat p = turn * Quat{x, y, z, 0} * back(turn), t = turn * q;
    row[0] = t.x, row[1] = t.y, row[2] = t.z, row[3] = t.w;
    row[4] = p.x + from[0], row[5] = p.y + from[1], row[6] = p.z + from[2];
}

// Rows the pose has nothing for (a piece of clothing that looked otherwise then) would stay where the animation has them and
// stretch away from the body. Before the others are written each is seen from the nearest of those, NEAR; after, put back there.
void leaveBody(float* base, int count, const uint16_t* src, uint16_t* near_) {
    for (int r = 0; r < count; r++) {
        near_[r] = kNoBone;
        float* row = base + static_cast<size_t>(r) * (kRow / 4);
        if (src[r] != kNoBone || !validRow(row)) continue;
        float best = 1e9f;
        for (int n = 0; n < count; n++) {
            const float* o = base + static_cast<size_t>(n) * (kRow / 4);
            if (src[n] == kNoBone || !validRow(o)) continue;
            const float x = o[4] - row[4], y = o[5] - row[5], z = o[6] - row[6], d = x * x + y * y + z * z;
            if (d < best) best = d, near_[r] = static_cast<uint16_t>(n);
        }
        if (near_[r] == kNoBone) continue;
        const float* o = base + static_cast<size_t>(near_[r]) * (kRow / 4);
        const float zero[3] = {0, 0, 0};
        moveRow(row, back(turnOfRow(o)), turnOfRow(row), row[4] - o[4], row[5] - o[5], row[6] - o[6], zero);
    }
}
int followBody(float* base, int count, const uint16_t* near_) {
    int followed = 0;
    for (int r = 0; r < count; r++) {
        if (near_[r] == kNoBone) continue;
        float* row = base + static_cast<size_t>(r) * (kRow / 4);
        const float* o = base + static_cast<size_t>(near_[r]) * (kRow / 4);
        moveRow(row, turnOfRow(o), turnOfRow(row), row[4], row[5], row[6], o + 4);
        followed++;
    }
    return followed;
}

bool applyHeld(uint8_t* skeleton, const Pose* pose, float weight, bool countStats) {
    if (!pose) return false;
    const int count = *reinterpret_cast<int*>(skeleton + kCount);
    if (count <= 0 || count > kMaxBones || !*reinterpret_cast<uint8_t**>(skeleton)) return false;
    PartRef curParts[kMaxParts];
    int curPartCount = 0;
    uint32_t curPartsHash = 0;
    const int bones = readParts(skeleton, curParts, &curPartCount, &curPartsHash);
    const uint16_t* map = mapOf(skeleton, count);
    const float w = weight / 32767.0f;
    float* base = rows(skeleton, count);
    float* locBase = locals(skeleton);
    const bool hasLocals = pose->locals.size() == pose->bones.size();
    if (count == static_cast<int>(pose->bones.size()) && curPartsHash == pose->partsHash && layoutOf(map, bones) == pose->layout) {
        if (countStats) g_applied++;
        float* row = base;
        for (const Bone& b : pose->bones) {
            blendRow(row, b, weight, w);
            row += kRow / 4;
        }
        if (hasLocals) {
            float* lrow = locBase;
            for (const Bone& b : pose->locals) {
                blendRow(lrow, b, weight, w);
                lrow += kRow / 4;
            }
        }
        return true;
    }
    // Safe per-part remap: handles both LOD changes (same parts, fewer active rows) AND attached/detached props or
    // held weapons/grenades (a part added or removed). Each row of a matching part (same part pointer & bone count) that the
    // pose has goes back; the others follow the nearest one that did, so that nothing stretches. Left whole to the game when
    // one row was missing, the body walked on while its clothes went back.
    if (pose->boneIds && pose->parts && pose->boneIds->size() == pose->bones.size()) {
        // Build recorded bone-id -> recorded row index table (stack-allocated, max 4096).
        uint16_t recBoneToRow[4096];
        const auto& recParts = *pose->parts;
        int recTotalBones = 0;
        for (const PartRef& rp : recParts) recTotalBones = std::max<int>(recTotalBones, rp.startBone + rp.boneCount);
        recTotalBones = std::min(recTotalBones, 4096);
        for (int b = 0; b < recTotalBones; b++) recBoneToRow[b] = kNoBone;
        const auto& ids = *pose->boneIds;
        for (size_t i = 0; i < ids.size(); i++)
            if (ids[i] < static_cast<uint16_t>(recTotalBones)) recBoneToRow[ids[i]] = static_cast<uint16_t>(i);

        uint16_t srcForRow[kMaxBones];
        for (int r = 0; r < count; r++) srcForRow[r] = kNoBone;
        int rowsMatched = 0;
        for (int cp = 0; cp < curPartCount; cp++) {
            const PartRef& cur = curParts[cp];
            const PartRef* rec = nullptr;
            for (const PartRef& rp : recParts) {
                if (rp.ptr == cur.ptr && rp.boneCount == cur.boneCount) { rec = &rp; break; }
            }
            if (!rec) continue;
            for (int lb = 0; lb < cur.boneCount; lb++) {
                const int curBid = cur.startBone + lb;
                if (curBid >= bones) break;
                const uint16_t curRow = map[curBid];
                if (curRow >= static_cast<uint16_t>(count)) continue;
                const int recBid = rec->startBone + lb;
                const uint16_t recRow = recBid < recTotalBones ? recBoneToRow[recBid] : kNoBone;
                if (recRow == kNoBone) continue;
                if (srcForRow[curRow] == kNoBone) {
                    srcForRow[curRow] = recRow;
                    rowsMatched++;
                }
            }
        }
        if (rowsMatched > 0) {
            uint16_t near_[kMaxBones];
            leaveBody(base, count, srcForRow, near_);
            for (int r = 0; r < count; r++) {
                const uint16_t src = srcForRow[r];
                if (src == kNoBone) continue;
                blendRow(base + static_cast<size_t>(r) * (kRow / 4), pose->bones[src], weight, w);
                if (hasLocals) blendRow(locBase + static_cast<size_t>(r) * (kRow / 4), pose->locals[src], weight, w);
            }
            const int followed = followBody(base, count, near_);
            if (countStats) g_applied++, g_remapped++, g_followed += followed;
            return true;
        }
    }
    if (countStats) g_other++;
    return false;
}

// The bone B hangs on, -1 for none, as 0x4DA5A50 finds it: the body has its own list, what is worn another.
int parentOf(const uint8_t* skeleton, int b) {
    const int own = *reinterpret_cast<const int*>(skeleton + kOwnBones);
    const int16_t* list = b < own ? *reinterpret_cast<int16_t* const*>(*reinterpret_cast<uint8_t* const*>(skeleton + kPart) + 0x40)
                                  : *reinterpret_cast<int16_t* const*>(skeleton + kWornParents);
    return list ? list[b < own ? b : b - own] : -2;
}

// The skeleton's bones, each against its parent, into FRAME (of BYTES), where PLACES says.
void fillFrame(uint8_t* skeleton, float* frame, const uint16_t* places, uint32_t bytes) {
    const int count = *reinterpret_cast<int*>(skeleton + kCount), parts = *reinterpret_cast<int*>(skeleton + kParts);
    if (count <= 0 || count > kMaxBones) return;
    int bones = 0;
    for (int i = 0; i < parts && i < kMaxParts; i++) bones += *reinterpret_cast<uint16_t*>(*reinterpret_cast<uint8_t**>(skeleton + kPart + i * 8) + kPartBones);
    const uint16_t* map = mapOf(skeleton, count);
    for (int b = 0; b < bones; b++) {
        if (map[b] >= count) continue;
        const float* l = locals(skeleton) + static_cast<size_t>(map[b]) * (kRow / 4);
        if (!validRow(l)) continue;
        // All ones: the animation says nothing of it, and many bones share that spot.
        const auto put = [&](uint16_t at, const float* v, size_t n) {
            if (!(at & 0x8000) && at * 4u + 16u <= bytes && *reinterpret_cast<uint32_t*>(frame + at) != 0xFFFFFFFFu) memcpy(frame + at, v, n);
        };
        put(places[b * 6], l + 4, 12);
        put(places[b * 6 + 1], l, 16);
    }
}

// Each bone against its parent, from where the bones are.
void workOutLocals(uint8_t* skeleton) {
    const int count = *reinterpret_cast<int*>(skeleton + kCount), parts = *reinterpret_cast<int*>(skeleton + kParts);
    int bones = 0;
    for (int i = 0; i < parts && i < kMaxParts; i++) bones += *reinterpret_cast<uint16_t*>(*reinterpret_cast<uint8_t**>(skeleton + kPart + i * 8) + kPartBones);
    const uint16_t* map = mapOf(skeleton, count);
    float *base = rows(skeleton, count), *locBase = locals(skeleton);
    for (int b = 0; b < bones; b++) {
        if (map[b] >= count) continue;
        const int parent = parentOf(skeleton, b);
        if (parent < -1 || parent >= bones || (parent >= 0 && map[parent] >= count)) continue;
        const float* p = parent < 0 ? base - kRow / 4 : base + static_cast<size_t>(map[parent]) * (kRow / 4);  // the root lies before the first
        const float* o = base + static_cast<size_t>(map[b]) * (kRow / 4);
        if (!validRow(p) || !validRow(o) || std::fabs(p[8]) < 0.01f || std::fabs(p[9]) < 0.01f || std::fabs(p[10]) < 0.01f) continue;
        const Quat undo = back(turnOfRow(p)), q = undo * turnOfRow(o), d = undo * Quat{o[4] - p[4], o[5] - p[5], o[6] - p[6], 0} * turnOfRow(p);
        const float turn[4] = {q.x, q.y, q.z, q.w}, place[3] = {d.x / p[8], d.y / p[9], d.z / p[10]};
        float* l = locBase + static_cast<size_t>(map[b]) * (kRow / 4);
        memcpy(l, turn, sizeof(turn));
        memcpy(l + 4, place, sizeof(place));
    }
}

// The animation's FRAME holds each bone against its parent; PLACES says where: six numbers a bone, the first for its place,
// the second for its turn. Clothes and hair are worked out from the frame, not from the skeleton: left as the animation had
// it, they would follow a body that is not the one shown.
void tellClothes(uint8_t* skeleton, float* frame, const uint16_t* places) {
    __try {
        workOutLocals(skeleton);
        fillFrame(skeleton, frame, places, 0xFFFFFFFFu);
        g_framed++;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// Floats of a skeleton's memory: its rows, then for each bone its row. 0 if it can't be.
size_t sizeOf(uint8_t* skeleton) {
    __try {
        const int count = *reinterpret_cast<int*>(skeleton + kCount), parts = *reinterpret_cast<int*>(skeleton + kParts);
        if (count <= 0 || count > kMaxBones || parts <= 0 || parts > kMaxParts) return 0;
        size_t bones = 0;
        for (int i = 0; i < parts; i++) bones += *reinterpret_cast<uint16_t*>(*reinterpret_cast<uint8_t**>(skeleton + kPart + i * 8) + kPartBones);
        return static_cast<size_t>(2 * count + 1) * (kRow / 4) + (bones + 1) / 2;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool makeDouble(uint8_t* skeleton, const Pose* pose, uint8_t* head, float* memory, size_t floats) {
    __try {
        memcpy(head, skeleton, sizeof(Double::head));
        memcpy(memory, *reinterpret_cast<float**>(skeleton), floats * sizeof(float));
        *reinterpret_cast<float**>(head) = memory;
        if (sizeOf(head) != floats || !applyHeld(head, pose, 1, false)) return false;
        workOutLocals(head);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game copies the frame for clothes and hair in a job of its own, before or after the skeleton is posed.
struct Posed { uint8_t* skeleton; const uint16_t* places; void* frame; uint32_t bytes; };  // BYTES: of a copy laid out the same, 0 not known yet
std::unordered_map<const void*, Posed> g_owners;  // whose frames are whose, of those held
std::mutex g_ownersLock;

bool heldPed(const uint8_t* skeleton) {
    std::shared_lock<std::shared_mutex> lock(g_lock);
    const auto it = g_shown.find(skeleton);
    return it != g_shown.end() && it->second.ped && it->second.weight >= 1;
}

// SKELETON in the pose held, null if none is. Never the game's own: when the clothes are worked out it has already put
// what the animation says back in there, and they were told of somebody standing still.
std::shared_ptr<Double> posed(uint8_t* skeleton) {
    Held held;
    {
        std::shared_lock<std::shared_mutex> lock(g_lock);
        const auto it = g_shown.find(skeleton);
        if (it == g_shown.end() || !it->second.ped || it->second.weight < 1) return nullptr;
        held = it->second;
    }
    std::call_once(held.worn->once, [&] {
        const size_t floats = sizeOf(skeleton);
        if (!floats) return;
        held.worn->memory.resize(floats);
        held.worn->ok = makeDouble(skeleton, held.pose.get(), held.worn->head, held.worn->memory.data(), floats);
    });
    return held.worn->ok ? held.worn : nullptr;
}

uint8_t onPoseJob(uint8_t* job) {
    if (g_any) {
        auto* skeleton = *reinterpret_cast<uint8_t**>(job + 0x30);
        if (heldPed(skeleton)) {
            std::lock_guard<std::mutex> lock(g_ownersLock);
            Posed& p = g_owners[*reinterpret_cast<void**>(job + 0x40)];
            p = {skeleton, *reinterpret_cast<const uint16_t**>(job + 0x38), *reinterpret_cast<void**>(job + 0x28), p.skeleton == skeleton ? p.bytes : 0};
        }
    }
    return g_poseJob(job);
}

void fillGuarded(uint8_t* skeleton, const uint16_t* places, float* to, uint32_t bytes) {
    __try {
        fillFrame(skeleton, to, places, bytes);
        g_copied++;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
bool tell(const Posed& p, void* to, uint32_t bytes) {
    const auto worn = p.skeleton ? posed(p.skeleton) : nullptr;
    if (worn) fillGuarded(worn->head, p.places, static_cast<float*>(to), bytes);
    return worn != nullptr;
}

uint8_t onCopyJob(uint8_t* job) {
    if (!g_any) return g_copyJob(job);
    const void* owner = *reinterpret_cast<void**>(job + 0x58);
    auto* to = *reinterpret_cast<float**>(job + 0x28);
    const uint32_t bytes = *reinterpret_cast<uint32_t*>(job + 0x50);
    const bool plain = job[0x40] != 0;  // otherwise the copy is laid out differently
    Posed p{};
    {
        std::lock_guard<std::mutex> lock(g_ownersLock);
        const auto it = g_owners.find(owner);
        if (it != g_owners.end()) {
            if (plain) it->second.bytes = bytes;
            p = it->second;
        }
    }
    // A copy laid out otherwise can't be written in: what it is made from says the pose first.
    if (!plain && p.frame && *reinterpret_cast<void**>(job + 0x30) == p.frame && tell(p, p.frame, 0xFFFFFFFFu)) g_clothSources++;
    const uint8_t done = g_copyJob(job);
    // Never into what the body itself is posed from next.
    if (plain && to && to != p.frame) tell(p, to, bytes);
    return done;
}

// How many of the skeleton's bones FRAME has elsewhere: over 1 cm or some 10 degrees away.
int wrongBones(uint8_t* skeleton, const uint16_t* places, const float* frame, uint32_t bytes) {
    __try {
        const int count = *reinterpret_cast<int*>(skeleton + kCount), parts = *reinterpret_cast<int*>(skeleton + kParts);
        if (count <= 0 || count > kMaxBones) return 0;
        int bones = 0, wrong = 0;
        for (int i = 0; i < parts && i < kMaxParts; i++) bones += *reinterpret_cast<uint16_t*>(*reinterpret_cast<uint8_t**>(skeleton + kPart + i * 8) + kPartBones);
        const uint16_t* map = mapOf(skeleton, count);
        const auto said = [&](uint16_t at) { return !(at & 0x8000) && at * 4u + 16u <= bytes && *reinterpret_cast<const uint32_t*>(frame + at) != 0xFFFFFFFFu; };
        for (int b = 0; b < bones; b++) {
            if (map[b] >= count) continue;
            const float* l = locals(skeleton) + static_cast<size_t>(map[b]) * (kRow / 4);
            const uint16_t place = places[b * 6], turn = places[b * 6 + 1];
            if (!validRow(l)) continue;
            bool off = false;
            if (said(place)) for (int k = 0; k < 3; k++) off |= std::fabs(frame[place + k] - l[4 + k]) > 0.01f;
            if (said(turn)) {
                float dot = 0;
                for (int k = 0; k < 4; k++) dot += frame[turn + k] * l[k];
                off |= std::fabs(dot) < 0.996f;
            }
            wrong += off;
        }
        return wrong;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Simulated clothes work out a skeleton of their own from a frame: it must say the pose too, or the trousers walk on their own.
void dressCloth(uint8_t* job) {
    Posed p{};
    {
        std::lock_guard<std::mutex> lock(g_ownersLock);
        const auto it = g_owners.find(*reinterpret_cast<void**>(job + 0x58));
        if (it != g_owners.end()) p = it->second;
    }
    auto* frame = *reinterpret_cast<float**>(job + 0x28);
    const auto* layout = *reinterpret_cast<const uint8_t**>(job + 0x30);
    const auto worn = p.skeleton && frame && layout ? posed(p.skeleton) : nullptr;
    if (!worn) return;
    const uint32_t bytes = *reinterpret_cast<const uint32_t*>(layout + 0x34);
    if (frame != p.frame && bytes != p.bytes) {
        g_clothOther++, g_clothBytes = static_cast<int>(bytes), g_bodyBytes = static_cast<int>(p.bytes);
        return;
    }
    (frame == p.frame ? g_clothSame : g_clothCopies)++;
    const int wrong = wrongBones(worn->head, p.places, frame, bytes);
    if (wrong) g_clothWrong++;
    int most = g_clothMost;
    while (wrong > most && !g_clothMost.compare_exchange_weak(most, wrong)) {}
    fillGuarded(worn->head, p.places, frame, bytes);
}

uint8_t onClothJob(uint8_t* job) {
    if (g_any) dressCloth(job);
    const float speed = g_clothSpeed;
    float& step = *reinterpret_cast<float*>(job + kClothStep);
    const float was = step;
    if (speed >= 1 || !(was > 0) || was > kLongestStep) return g_clothJob(job);
    g_clothGot = was, g_clothGave = step = std::min(was / speed, kLongestStep), g_clothJobs++;
    const uint8_t done = g_clothJob(job);
    step = was;
    return done;
}

void onPass(uint8_t* skeleton, void* frame, void* places) {
    t_lastSkeleton = nullptr;
    g_pass(skeleton, frame, places);
    g_passes++;
    if (!g_any) return;
    Held held;
    {
        std::shared_lock<std::shared_mutex> lock(g_lock);
        const auto it = g_shown.find(skeleton);
        if (it == g_shown.end()) return;
        held = it->second;
    }
    if (!applyHeld(skeleton, held.pose.get(), held.weight, true)) return;
    t_lastSkeleton = skeleton;
    // Not while easing back: the game goes on from this frame then.
    if (held.ped && held.weight >= 1 && frame && places) tellClothes(skeleton, static_cast<float*>(frame), static_cast<const uint16_t*>(places));
}

void onPostPass(void* animComp, float dt, void* ctx) {
    uint8_t* skel = t_lastSkeleton;
    t_lastSkeleton = nullptr;
    g_postPass(animComp, dt, ctx);
    if (!skel || !g_any) return;
    Held held;
    {
        std::shared_lock<std::shared_mutex> lock(g_lock);
        const auto it = g_shown.find(skel);
        if (it == g_shown.end()) return;
        held = it->second;
    }
    applyHeld(skel, held.pose.get(), held.weight, false);
}

uint8_t* skeletonOfWheels(uint8_t* wheels) {
    __try {
        auto* entity = reinterpret_cast<void*>(*reinterpret_cast<uintptr_t*>(wheels + 8) & ~uintptr_t(0xF));
        return entity ? reinterpret_cast<uint8_t* (*)(void*)>(g_game + kSkeletonOf)(entity) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void onWheels(uint8_t* wheels) {
    g_wheels(wheels);
    if (!g_any) return;
    uint8_t* skeleton = skeletonOfWheels(wheels);
    Held held;
    {
        std::shared_lock<std::shared_mutex> lock(g_lock);
        const auto it = g_shown.find(skeleton);
        if (it == g_shown.end()) return;
        held = it->second;
    }
    if (applyHeld(skeleton, held.pose.get(), held.weight, false)) g_wheeled++;
}

}  // namespace

bool install(HMODULE module) {
    size_t size = 0;
    if (getGameVersion() != 1794606036 || !(g_game = static_cast<uint8_t*>(getGameImage(&size)))) return false;
    if (memcmp(g_game + kEntityOf, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13) || memcmp(g_game + kSkeletonOf, "\x56\x48\x83\xec\x20\x48\x89\xce\xe8", 9)) return false;
    if (hookInstall(module, g_game + kPass, reinterpret_cast<void*>(&onPass), reinterpret_cast<void**>(&g_pass),
                    "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53", 12) <= 0)
        return false;
    // Optional post-pass hook: re-applies the held pose after secondary controllers/hair/expressions run on the skeleton.
    hookInstall(module, g_game + kPostPass, reinterpret_cast<void*>(&onPostPass), reinterpret_cast<void**>(&g_postPass),
                "\x41\x56\x56\x57\x53\x48\x83\xec\x78\xc5\xf8\x29", 12);
    hookInstall(module, g_game + kWheels, reinterpret_cast<void*>(&onWheels), reinterpret_cast<void**>(&g_wheels),
                "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\xb8\xa0", 12);
    if (hookInstall(module, g_game + kPoseJob, reinterpret_cast<void*>(&onPoseJob), reinterpret_cast<void**>(&g_poseJob),
                    "\x41\x57\x41\x56\x56\x57\x53\x48\x83\xec\x30\x48", 12) > 0)
        hookInstall(module, g_game + kCopyJob, reinterpret_cast<void*>(&onCopyJob), reinterpret_cast<void**>(&g_copyJob),
                    "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53", 12);
    if (hookInstall(module, g_game + kClothJob, reinterpret_cast<void*>(&onClothJob), reinterpret_cast<void**>(&g_clothJob),
                    "\x41\x57\x41\x56\x41\x55\x41\x54\x56\x57\x55\x53", 12) <= 0)
        logLine("Rewind: the cloth's time is OFF");
    return true;
}

void clothTime(float speed) { g_clothSpeed = speed; }

std::shared_ptr<const Pose> read(const Entity& e) {
    static Bone objBones[kMaxBones];
    static Bone locBones[kMaxBones];
    static uint16_t rowToBone[kMaxBones];
    static PartRef parts[kMaxParts];
    if (!g_pass) return nullptr;
    auto pose = std::make_shared<Pose>();
    int partCount = 0;
    const int count = copyBones(e, objBones, locBones, rowToBone, parts, &partCount, &pose->layout, &pose->partsHash);
    if (!count) return nullptr;
    pose->bones.assign(objBones, objBones + count);
    pose->locals.assign(locBones, locBones + count);
    pose->boneIds = cachedBoneIds(pose->layout, rowToBone, count);
    pose->parts = cachedParts(pose->partsHash, parts, partCount);
    return pose;
}

void hold(const Entity& e, std::shared_ptr<const Pose> pose, float weight) {
    if (!g_pass || !pose) return;
    bool ped = false;
    if (const uint8_t* skeleton = skeletonGuarded(e, &ped)) g_next[skeleton] = {std::move(pose), weight, ped, std::make_shared<Double>()};
}

static void applyDirectGuarded(uint8_t* skeleton, const Pose* pose) {
    __try {
        applyHeld(skeleton, pose, 1.0f, true);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void applyDirect(const Entity& e, const std::shared_ptr<const Pose>& pose) {
    if (!g_pass || !pose) return;
    if (uint8_t* skeleton = skeletonGuarded(e)) applyDirectGuarded(skeleton, pose.get());
}

void show() {
    std::unique_lock<std::shared_mutex> lock(g_lock);
    g_shown.swap(g_next);
    g_next.clear();
    g_any = !g_shown.empty();
    if (g_any) return;
    std::lock_guard<std::mutex> owners(g_ownersLock);
    g_owners.clear();
}

struct Drift { int frames, compared, off, worstBone; float worst; Bone want, got; int bad[kMaxBones]; };
static Drift g_drift;

void watch(const Entity& e) {
    const uint8_t* skeleton = skeletonGuarded(e);
    std::shared_ptr<const Pose> want;
    {
        std::shared_lock<std::shared_mutex> lock(g_lock);
        const auto it = g_shown.find(skeleton);
        if (!skeleton || it == g_shown.end() || it->second.weight < 1) return;
        want = it->second.pose;
    }
    g_drift.frames++;
    const auto got = read(e);
    if (!got || !want->boneIds || got->layout != want->layout || got->bones.size() != want->bones.size()) return;
    g_drift.compared++;
    bool off = false;
    for (size_t i = 0; i < got->bones.size(); i++) {
        const Bone &a = want->bones[i], &b = got->bones[i];
        if (unread(a) || unread(b)) continue;
        const float x = a.p[0] - b.p[0], y = a.p[1] - b.p[1], z = a.p[2] - b.p[2], d = std::sqrt(x * x + y * y + z * z);
        if (d > 0.01f) off = true, g_drift.bad[i]++;
        if (d > g_drift.worst) g_drift.worst = d, g_drift.worstBone = (*got->boneIds)[i], g_drift.want = a, g_drift.got = b;
    }
    g_drift.off += off;
}

std::string drift() {
    char text[720];
    int rows = 0, first = -1;
    for (int i = 0; i < kMaxBones; i++) if (g_drift.bad[i]) rows++, first = first < 0 ? i : first;
    const Drift& d = g_drift;
    snprintf(text, sizeof(text), "%d frames, %d compared, %d off by over 1 cm, %d rows (first %d), worst %.3f m bone %d wanted %.2f %.2f %.2f got %.2f %.2f %.2f; cloth worked out %d times, last step %.5f s made %.5f; its frames: body's %d, copies %d, laid out otherwise %d (%d bytes, body %d), sources told %d, wrong %d (up to %d bones)",
             d.frames, d.compared, d.off, rows, first, d.worst, d.worstBone, d.want.p[0], d.want.p[1], d.want.p[2], d.got.p[0], d.got.p[1], d.got.p[2], g_clothJobs.exchange(0), g_clothGot.load(), g_clothGave.load(), g_clothSame.exchange(0), g_clothCopies.exchange(0),
             g_clothOther.exchange(0), g_clothBytes.load(), g_bodyBytes.load(), g_clothSources.exchange(0), g_clothWrong.exchange(0), g_clothMost.exchange(0));
    g_drift = {};
    return text;
}

Stats stats() { return {g_passes.exchange(0), g_applied.exchange(0), g_remapped.exchange(0), g_other.exchange(0), g_wheeled.exchange(0), g_followed.exchange(0), g_framed.exchange(0), g_copied.exchange(0)}; }

}  // namespace poses
