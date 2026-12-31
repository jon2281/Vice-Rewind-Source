// poses.cpp against a skeleton laid out like the game's: what is read comes back whatever the animation says.
#include "main.h"

#include "poses.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(x) ((x) ? void() : (printf("FAILED line %d: %s\n", __LINE__, #x), exit(1)))
constexpr int kBones = 3;
static uint8_t* g;
static float g_rows[(2 * (kBones + 2) + 1) * 12 + 8];  // against the parent, the root, against the entity, then the map
static uint8_t g_skeleton[0x200], g_part[0x80], g_partExtra[0x80];
static float g_animation = 0;
static void (*g_detour)(uint8_t*, void*, void*);
static void (*g_postDetour)(void*, float, void*);
static void (*g_wheelsDetour)(uint8_t*);
static uint8_t (*g_poseJobDetour)(uint8_t*);
static uint8_t (*g_copyJobDetour)(uint8_t*);
static uint8_t (*g_clothDetour)(uint8_t*);
static float g_step;
static uint8_t clothJob(uint8_t* job) { g_step = *reinterpret_cast<float*>(job + 0x48); return 1; }
extern "C" void logLine(const char*) {}
static uint8_t poseJob(uint8_t* job) { g_detour(*reinterpret_cast<uint8_t**>(job + 0x30), *reinterpret_cast<void**>(job + 0x28), *reinterpret_cast<void**>(job + 0x38)); return 1; }
static uint8_t copyJob(uint8_t* job) { memcpy(*reinterpret_cast<void**>(job + 0x28), *reinterpret_cast<void**>(job + 0x30), *reinterpret_cast<uint32_t*>(job + 0x50)); return 1; }

extern "C" uint32_t getGameVersion() { return 1794606036; }
extern "C" void* getGameImage(size_t* size) { *size = 0x6000000; return g; }
static float* bone(int i) { return g_rows + (kBones + 1 + i) * 12; }
static float* localBone(int i) { return g_rows + i * 12; }
static void pass(uint8_t* skel, void*, void*) {  // the game's: every bone at the animation's place, not turned
    const int n = *reinterpret_cast<int*>(skel + 0x1D8);
    for (int i = 0; i < n; i++) {
        const float row[12] = {0, 0, 0, 1, g_animation, static_cast<float>(i), 0, 0, 1.05f, 1.05f, 1.05f, 0};
        memcpy(g_rows + i * 12, row, sizeof(row));
        memcpy(g_rows + (n + 1 + i) * 12, row, sizeof(row));
    }
}
static void postPass(void*, float, void*) {  // simulates secondary hair/expression pass overwriting a bone after kPass
    bone(2)[4] = 99.0f;
}
static void turnWheels(uint8_t*) { bone(0)[4] = 77.0f; }  // the game writes the wheel's own turn, last of all
extern "C" int hookInstall(HMODULE, void* target, void* detour, void** original, const void*, int) {
    if (static_cast<uint8_t*>(target) == g + 0x4DA5740) {
        g_detour = reinterpret_cast<void (*)(uint8_t*, void*, void*)>(detour);
        *original = reinterpret_cast<void*>(&pass);
        return 1;
    }
    if (static_cast<uint8_t*>(target) == g + 0x4EECDC0) {
        g_postDetour = reinterpret_cast<void (*)(void*, float, void*)>(detour);
        *original = reinterpret_cast<void*>(&postPass);
        return 1;
    }
    if (static_cast<uint8_t*>(target) == g + 0x4E2A0D0) {
        g_wheelsDetour = reinterpret_cast<void (*)(uint8_t*)>(detour);
        *original = reinterpret_cast<void*>(&turnWheels);
        return 1;
    }
    if (static_cast<uint8_t*>(target) == g + 0x48AB3F0) {
        g_poseJobDetour = reinterpret_cast<uint8_t (*)(uint8_t*)>(detour);
        *original = reinterpret_cast<void*>(&poseJob);
        return 1;
    }
    if (static_cast<uint8_t*>(target) == g + 0x48ADB00) {
        g_copyJobDetour = reinterpret_cast<uint8_t (*)(uint8_t*)>(detour);
        *original = reinterpret_cast<void*>(&copyJob);
        return 1;
    }
    if (static_cast<uint8_t*>(target) == g + 0x48B0590) {
        g_clothDetour = reinterpret_cast<uint8_t (*)(uint8_t*)>(detour);
        *original = reinterpret_cast<void*>(&clothJob);
        return 1;
    }
    CHECK(false);
    return 0;
}
static uint8_t g_ped[0x40];
static void* same(void*) { return g_ped; }
static void* skeleton(void*) { return g_skeleton; }
static void put(size_t rva, const char* start, size_t n, void* fn) {  // the bytes install() checks, then a jump
    memcpy(g + rva, start, n);
    uint8_t jump[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
    memcpy(jump + 2, &fn, 8);
    memcpy(g + rva, jump, sizeof(jump));
}

int main() {
    g = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x6000000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    memcpy(g + 0x4372D0, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x83\xec\x38", 13);
    memcpy(g + 0x4E258A0, "\x56\x48\x83\xec\x20\x48\x89\xce\xe8", 9);
    CHECK(poses::install(nullptr));
    put(0x4372D0, "", 0, reinterpret_cast<void*>(&same));
    put(0x4E258A0, "", 0, reinterpret_cast<void*>(&skeleton));
    void *rows = g_rows, *part = g_part;
    memcpy(g_skeleton, &rows, 8);
    *reinterpret_cast<int*>(g_skeleton + 0x14) = 1;
    memcpy(g_skeleton + 0x18, &part, 8);
    *reinterpret_cast<int*>(g_skeleton + 0x1D8) = kBones;
    *reinterpret_cast<uint16_t*>(g_part + 0x6C) = kBones;
    auto* map = reinterpret_cast<int16_t*>(g_rows + (2 * kBones + 1) * 12);
    for (int i = 0; i < kBones; i++) map[i] = static_cast<int16_t>(i);

    const Entity ped{1, 1};
    g_ped[0x30] = 3;
    static int16_t parents[kBones] = {-1, 0, 1};
    void* up = parents;
    memcpy(g_part + 0x40, &up, 8);
    *reinterpret_cast<int*>(g_skeleton + 0x1D0) = kBones;
    g_animation = 5;
    g_detour(g_skeleton, nullptr, nullptr);
    bone(1)[0] = 1, bone(1)[3] = 0;  // the ragdoll turned one bone after the animation
    const auto pose = poses::read(ped);
    CHECK(pose && pose->bones.size() == kBones);
    g_animation = 9;
    g_detour(g_skeleton, nullptr, nullptr);
    CHECK(bone(1)[4] == 9);
    poses::hold(ped, pose, 1);
    poses::show();
    g_detour(g_skeleton, nullptr, nullptr);
    g_postDetour(nullptr, 0.016f, nullptr);  // secondary pass ran after kPass: pose must still hold
    poses::watch(ped);
    CHECK(poses::drift().find("1 compared, 0 off") != std::string::npos);
    bone(2)[4] += 1;
    poses::watch(ped);
    CHECK(poses::drift().find("1 off by over 1 cm, 1 rows (first 2), worst 1.000") != std::string::npos);
    bone(2)[4] -= 1;
    CHECK(bone(1)[4] == 5 && bone(1)[0] > 0.999f && bone(1)[3] < 0.001f && bone(2)[4] == 5 && bone(2)[5] == 2 &&
          bone(1)[8] > 1.049f && bone(1)[8] < 1.051f && localBone(1)[4] == 5);
    static uintptr_t wheels[2] = {0, 0x100007};  // the entity, with bits of the game's own
    g_wheelsDetour(reinterpret_cast<uint8_t*>(wheels));
    CHECK(bone(0)[4] == 5);
    // A bone that is garbage for a frame is left to the game; the others still go back.
    bone(2)[0] = bone(2)[1] = bone(2)[2] = bone(2)[3] = 0;
    const auto partial = poses::read(ped);
    CHECK(partial && unread(partial->bones[2]) && !unread(partial->bones[1]));
    poses::hold(ped, partial, 1);
    poses::show();
    g_detour(g_skeleton, nullptr, nullptr);
    CHECK(bone(1)[4] == 5 && bone(2)[4] == 9);
    poses::hold(ped, pose, 0.5f);
    poses::show();
    g_detour(g_skeleton, nullptr, nullptr);
    CHECK(bone(1)[4] == 7 && bone(1)[0] > 0.7f && bone(1)[0] < 0.71f);
    poses::hold(ped, pose, 1);
    poses::show();
    // Higher-LOD pose (3 bones) applied to a lower-LOD skeleton (2 active rows: bone 1 -> row 0, bone 2 -> row 1):
    // every current row is covered, so full remap succeeds without leaving stale bones.
    *reinterpret_cast<int*>(g_skeleton + 0x1D8) = 2;
    auto* map2 = reinterpret_cast<int16_t*>(g_rows + (2 * 2 + 1) * 12);
    map2[0] = -1, map2[1] = 0, map2[2] = 1;
    g_detour(g_skeleton, nullptr, nullptr);
    const auto lodStats = poses::stats();
    auto bone2 = [](int i) { return g_rows + (2 + 1 + i) * 12; };
    CHECK(bone2(0)[4] == 5 && bone2(0)[0] > 0.999f && bone2(1)[4] == 5 && bone2(1)[5] == 2 && lodStats.remapped == 1 && lodStats.otherLayout == 0);
    // Two of three rows exist in a pose taken with less detail: they go back, and the third keeps its place against the nearest.
    const auto coarse = std::make_shared<Pose>(*pose);
    coarse->bones.pop_back(), coarse->locals.pop_back();
    coarse->boneIds = std::make_shared<const std::vector<uint16_t>>(std::vector<uint16_t>{0, 1});
    poses::hold(ped, coarse, 1);
    poses::show();
    *reinterpret_cast<int*>(g_skeleton + 0x1D8) = kBones;
    map[0] = 0, map[1] = 1, map[2] = 2;
    g_detour(g_skeleton, nullptr, nullptr);
    CHECK(bone(0)[4] == 5 && bone(1)[4] == 5 && bone(1)[0] > 0.999f && std::fabs(bone(2)[4] - 5) < 0.01f && poses::stats().remapped == 1);
    // Nothing in common: left to the game.
    const auto stranger = std::make_shared<Pose>(*coarse);
    stranger->boneIds = std::make_shared<const std::vector<uint16_t>>(std::vector<uint16_t>{0xFFFF, 0xFFFF});
    *reinterpret_cast<int*>(g_skeleton + 0x1D8) = kBones;
    poses::hold(ped, stranger, 1);
    poses::show();
    g_detour(g_skeleton, nullptr, nullptr);
    CHECK(bone(1)[4] == 9 && poses::stats().otherLayout == 1);
    // Extra part attached (e.g. grenade/weapon prop in hand, shifting partsHash): Part 0 still remaps 100% cleanly!
    void* partExtra = g_partExtra;
    *reinterpret_cast<int*>(g_skeleton + 0x14) = 2;
    memcpy(g_skeleton + 0x18 + 8, &partExtra, 8);
    *reinterpret_cast<uint16_t*>(g_partExtra + 0x6C) = 1;
    *reinterpret_cast<int*>(g_skeleton + 0x1D8) = kBones + 1;
    auto* mapExtra = reinterpret_cast<int16_t*>(g_rows + (2 * (kBones + 1) + 1) * 12);
    for (int i = 0; i < kBones + 1; i++) mapExtra[i] = static_cast<int16_t>(i);
    poses::hold(ped, pose, 1);
    poses::show();
    g_detour(g_skeleton, nullptr, nullptr);
    auto boneExtra = [](int i) { return g_rows + (kBones + 1 + 1 + i) * 12; };
    CHECK(boneExtra(1)[4] == 5 && boneExtra(1)[0] > 0.999f && poses::stats().remapped == 1);
    // The extra part is not in the pose: it keeps its place on the nearest bone, the one after bone 2 (1 further, not turned).
    CHECK(std::fabs(boneExtra(3)[4] - 5) < 0.01f && std::fabs(boneExtra(3)[5] - 3) < 0.01f);
    *reinterpret_cast<int*>(g_skeleton + 0x14) = 1;
    *reinterpret_cast<int*>(g_skeleton + 0x1D8) = kBones;
    poses::show();
    map[0] = 0, map[1] = 1, map[2] = 2;
    g_detour(g_skeleton, nullptr, nullptr);
    CHECK(bone(1)[4] == 9);
    // The frame the clothes are worked out from says what the skeleton says, each bone against its parent.
    float root[12] = {0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0};
    memcpy(bone(-1), root, sizeof(root));
    float frame[kBones * 8 + 4];
    memset(frame, 0xFF, sizeof(frame));  // the last spot: nothing said, shared
    uint16_t places[kBones * 6] = {};
    for (int i = 0; i < kBones; i++) places[i * 6] = static_cast<uint16_t>(i * 8), places[i * 6 + 1] = static_cast<uint16_t>(i * 8 + 4);
    for (int i = 0; i < kBones * 8; i++) frame[i] = 0;
    places[2 * 6] = kBones * 8;
    poses::hold(ped, pose, 1);
    poses::show();
    g_detour(g_skeleton, frame, places);
    CHECK(std::fabs(frame[0] - 5) < 0.01f && std::fabs(frame[8 + 1] - 1 / 1.05f) < 0.01f && frame[12] > 0.999f && std::fabs(frame[20]) > 0.999f);
    CHECK(*reinterpret_cast<uint32_t*>(frame + kBones * 8) == 0xFFFFFFFFu);
    // And so does the copy the game makes of it, even of a frame the animation has written anew.
    uint8_t pj[0x60] = {}, cj[0x60] = {};
    float copy[kBones * 8 + 4];
    const auto set = [](uint8_t* job, size_t at, const void* v) { memcpy(job + at, &v, 8); };
    set(pj, 0x28, frame), set(pj, 0x30, g_skeleton), set(pj, 0x38, places), set(pj, 0x40, &pj);
    CHECK(g_poseJobDetour(pj) == 1);
    for (int i = 0; i < kBones * 8; i++) frame[i] = 0;
    set(cj, 0x28, copy), set(cj, 0x30, frame), set(cj, 0x58, &pj);
    cj[0x40] = 1, *reinterpret_cast<uint32_t*>(cj + 0x50) = sizeof(copy);
    CHECK(g_copyJobDetour(cj) == 1 && std::fabs(copy[0] - 5) < 0.01f && frame[0] == 0);
    CHECK(*reinterpret_cast<uint32_t*>(copy + kBones * 8) == 0xFFFFFFFFu);
    // The frame cloth is worked out from says the pose too, whatever the animation wrote in it.
    uint8_t layout[0x40] = {}, wear[0x60] = {};
    *reinterpret_cast<uint32_t*>(layout + 0x34) = sizeof(copy);
    for (int i = 0; i < kBones * 8; i++) copy[i] = 0;
    set(wear, 0x28, copy), set(wear, 0x30, layout), set(wear, 0x58, &pj);
    // By then the game has put the animation's own back in the skeleton: it is the pose held that counts, not that.
    for (int i = 0; i < kBones * 12; i++) g_rows[i] = i % 12 == 3;
    poses::drift();
    CHECK(g_clothDetour(wear) == 1 && std::fabs(copy[0] - 5) < 0.01f && poses::drift().find("copies 1, laid out otherwise 0") != std::string::npos);
    *reinterpret_cast<uint32_t*>(layout + 0x34) = 32;  // laid out otherwise: left alone
    copy[0] = 0;
    CHECK(g_clothDetour(wear) == 1 && copy[0] == 0 && poses::drift().find("laid out otherwise 1 (32 bytes") != std::string::npos);
    // Cloth gets the full time while the game's is slowed, no more than it can take, and its own again afterwards.
    uint8_t cloth[0x60] = {};
    float& step = *reinterpret_cast<float*>(cloth + 0x48);
    step = 0.0016f;
    poses::clothTime(0.1f);
    CHECK(g_clothDetour(cloth) == 1 && std::fabs(g_step - 0.016f) < 1e-5f && step == 0.0016f);
    step = 0.016f;
    CHECK(g_clothDetour(cloth) == 1 && g_step < 0.034f);
    poses::clothTime(1);
    CHECK(g_clothDetour(cloth) == 1 && g_step == 0.016f);
    puts("poses: ok");
}
