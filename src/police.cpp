// The record's level and its meaning were found by Gamen0ut for Kerosene (research/heat/NOTES.md); the way to the records is
// that of LAW::_SET_RECOGNITION_FOR_PED, with its lock. Times in a record are the game's clock: they need no shift, the
// clock goes back as well.
#include "police.h"
#include "natives.h"

#include <algorithm>
#include <cstring>

namespace police {
namespace {

constexpr uint32_t kBuild = 1794606036;
constexpr size_t kPedOf = 0x526E340, kLawOf = 0x4F68B80, kKnownOf = 0xC7FF90, kLock = 0x92C73E8, kEnter = 0x4B40, kLeave = 0x4D9DAB0;
constexpr size_t kChaseOf = 0x52FB8A0, kTable = 0x58, kChases = 0x56F0, kBucket = 0x110, kScore = 0x5F28, kChaseScore = 0xB1F0;
constexpr uint32_t kLevels[6] = {0xDCE6E966u, 0xB846A9F9u, 0x79899614u, 0x622EEB4Eu, 0x5D81EFFBu, 0x9326A70Cu}, kLevelTag = 0x6B1418B5u;
constexpr int kMostRecords = 16;
constexpr double kRaiseSeconds = 0.4;  // for the game to write the records of a new chase

uintptr_t g_game = 0;
double g_raised = -1;

template <class T>
T get(uintptr_t at) {
    T v;
    memcpy(&v, reinterpret_cast<const void*>(at), sizeof(v));
    return v;
}

struct Live {
    uint32_t force;
    uintptr_t at;
};

// The game's hash table: buckets of 16 marks (free from 0x80 on), then 16 times a key and what it leads to.
template <class F>
void each(uintptr_t table, F f) {
    const uint32_t buckets = get<uint32_t>(table);
    const uintptr_t first = get<uintptr_t>(table + 8);
    if (!first || buckets > 64) return;
    for (uint32_t b = 0; b < buckets; b++)
        for (int i = 0; i < 16; i++) {
            const uintptr_t bucket = first + b * kBucket;
            if (get<uint8_t>(bucket + i) >= 0x80) continue;
            const uintptr_t to = get<uintptr_t>(bucket + 24 + i * 16);
            if (to) f(get<uint32_t>(bucket + 16 + i * 16), to);
        }
}

uintptr_t component(Ped player, size_t of) {
    const uintptr_t ped = reinterpret_cast<uintptr_t (*)(const Entity*)>(g_game + kPedOf)(&player);
    return ped ? reinterpret_cast<uintptr_t (*)(uint32_t)>(g_game + of)(get<uint32_t>(ped + 0x9C)) : 0;
}

struct Lock {
    Lock() { reinterpret_cast<void (*)(uintptr_t)>(g_game + kEnter)(g_game + kLock); }
    ~Lock() { reinterpret_cast<void (*)(uintptr_t)>(g_game + kLeave)(g_game + kLock); }
};

int records(Ped player, Live* out) {
    const uintptr_t known = component(player, kKnownOf);
    int n = 0;
    if (known) each(known + kTable, [&](uint32_t, uintptr_t forces) {
        each(forces, [&](uint32_t force, uintptr_t list) {
            const uint32_t count = get<uint32_t>(list + 4);
            const uintptr_t items = get<uintptr_t>(list + 8);
            for (uint32_t i = 0; items && i < count && i < 8 && n < kMostRecords; i++) {
                const uintptr_t r = get<uintptr_t>(items + i * 8);
                if (r && get<uint32_t>(r + kLevel + 4) == kLevelTag) out[n++] = {force, r};
            }
        });
    });
    return n;
}

void write(uintptr_t at, const Record& r, size_t from, size_t to) { memcpy(reinterpret_cast<void*>(at + from), r.bytes.data() + from, to - from); }

int levelAt(uintptr_t at) {
    const uint32_t v = get<uint32_t>(at + kLevel);
    for (int i = 0; i < 6; i++) if (kLevels[i] == v) return i + 1;
    return 0;
}

}  // namespace

bool install() {
    size_t size = 0;
    if (getGameVersion() != kBuild) return false;
    g_game = reinterpret_cast<uintptr_t>(getGameImage(&size));
    // The first bytes of what is called, so that another build is left alone.
    if (!g_game || size < 0xABBF000 || memcmp(reinterpret_cast<void*>(g_game + kKnownOf), "\xB8\x11\x05\x00\x00\x48\x8D\x15", 8) != 0) g_game = 0;
    return g_game != 0;
}

int level(const Record& r) { return levelAt(reinterpret_cast<uintptr_t>(r.bytes.data())); }

std::shared_ptr<const Known> read(Ped player) {
    if (!g_game) return nullptr;
    auto k = std::make_shared<Known>();
    k->stars = PLAYER::GET_PLAYER_WANTED_LEVEL(player);
    k->inSight = k->stars > 0 && LAW::_GET_TIME_SINCE_LAST_SEEN_BY_LAW(player, 0, FALSE) < 1.0f;
    const uintptr_t law = component(player, kLawOf);
    if (!law) return nullptr;
    const Lock lock;
    k->score = get<int>(law + kScore);
    Live live[kMostRecords];
    const int n = records(player, live);
    for (int i = 0; i < n; i++) {
        if (levelAt(live[i].at) == 0) continue;
        k->records.push_back({live[i].force, {}});
        memcpy(k->records.back().bytes.data(), reinterpret_cast<const void*>(live[i].at), kRecordEnd);
    }
    for (size_t c = 0; c < kSightings; c++)
        memcpy(k->seen.data() + c * (kSeenTo - kSeenFrom), reinterpret_cast<const void*>(law + kChases + c * kSighting + kSeenFrom), kSeenTo - kSeenFrom);
    return k;
}

void forget() { g_raised = -1; }

bool goTo(Ped player, const Known& then) {
    const uintptr_t law = g_game ? component(player, kLawOf) : 0;
    if (!law) return true;
    const double t = GetTickCount64() / 1000.0;
    const int stars = PLAYER::GET_PLAYER_WANTED_LEVEL(player);
    int top = 0, missing = 0;
    {
        const Lock lock;
        Live live[kMostRecords];
        const int n = records(player, live);
        std::vector<bool> used(n);
        for (const Record& r : then.records) {
            top = std::max(top, level(r));
            int i = 0;
            while (i < n && (used[i] || live[i].force != r.force)) i++;
            if (i == n) {
                missing++;
                continue;
            }
            used[i] = true;
            write(live[i].at, r, kLook, kPairs);
            write(live[i].at, r, kPairs + 4, kPairs + 8);
            write(live[i].at, r, kLevel, kRecordEnd);
        }
        for (int i = 0; i < n; i++)
            if (!used[i]) memset(reinterpret_cast<void*>(live[i].at + kLevel), 0, 4);
        for (size_t c = 0; c < kSightings; c++)
            memcpy(reinterpret_cast<void*>(law + kChases + c * kSighting + kSeenFrom), then.seen.data() + c * (kSeenTo - kSeenFrom), kSeenTo - kSeenFrom);
    }
    if (t - g_raised < kRaiseSeconds) return false;
    // The alert is over: a chase makes the game write its records again, and they are filled in at the next step.
    const int want = missing ? std::max(then.stars, top) : then.stars;
    if (stars == want && !missing) {
        if (want > 0 && get<int>(law + kScore) != then.score) {  // a new chase adds its own to the score
            memcpy(reinterpret_cast<void*>(law + kScore), &then.score, sizeof(int));
            const uintptr_t chase = reinterpret_cast<uintptr_t (*)(uint32_t, int)>(g_game + kChaseOf)(get<uint32_t>(law + kChases), 0);
            if (chase) memcpy(reinterpret_cast<void*>(chase + kChaseScore), &then.score, sizeof(int));
        }
        return true;
    }
    if (stars >= want && (stars > want || want == 0)) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(player);
        AUDIO::CANCEL_ALL_POLICE_REPORTS();
    }
    if (want > 0) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(player, want);
    if (want > 0 || missing) g_raised = t;
    return false;
}

}  // namespace police
