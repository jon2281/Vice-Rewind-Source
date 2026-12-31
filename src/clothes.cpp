// The way to a ped's pieces, to their keys and to the wardrobe, and the game's own build of a look, come from Kerosene
// (MIT, metaped.cpp and wardrobe.cpp, with nvianin's and arcalone's findings).
#include "clothes.h"
#include "natives.h"

#include <algorithm>
#include <cstring>

namespace clothes {
namespace {

constexpr uint32_t kBuild = 1794606036;
constexpr size_t kPedOf = 0x526E340, kLookOf = 0xFE83B0, kKeyOf = 0x1A67930, kLoaded = 0x19E4DD0, kLoad = 0x7A0E80;
constexpr size_t kPedPool = 0xABB6918, kNewLook = 0x1AD8D40, kTie = 0x1AD8A60, kFill = 0x2772770, kMake = 0x27993D0;
constexpr size_t kMade = 0x384FD20, kCopyMade = 0x2FA9450, kFailed = 0x2799220, kCopyFailed = 0x13B41F0, kNothing = 0x4380;
constexpr uint32_t kCharacter = 0x4F31C2D3u, kWardrobe = 0x350BCC77u, kWardrobeSlot = 0x3DABBFA7u, kMan = 0x28B9713Fu, kWoman = 0xF31883A7u, kLucia = 0xD058819Fu;
constexpr int kMostPieces = 256;
constexpr double kSettle = 2.0;    // the wardrobe is looked at again this long after a change
constexpr double kPatience = 6.0;  // for the pieces to load
constexpr double kAsk = 1.0, kStays = 1.0, kSwap = 0.4;
constexpr int kMostSwaps = 4;  // the game takes some pieces off by itself (a holster in a car): not fought for ever

uintptr_t g_game = 0;

struct Call {
    const void* data;
    uintptr_t run, copy, destroy;
};
struct Slot {
    uint32_t ped, look, flag, ref[2];
};
static_assert(sizeof(Slot) == 0x14);

template <class F>
F* at(size_t rva) { return reinterpret_cast<F*>(g_game + rva); }

uintptr_t pedOf(Ped ped) { return at<uintptr_t(const Entity*)>(kPedOf)(&ped); }

// The game may be building the look on another thread: a fault is "not now".
int readPieces(uintptr_t ped, Piece* out) {
    __try {
        const uintptr_t look = at<uintptr_t(uint32_t)>(kLookOf)(*reinterpret_cast<uint32_t*>(ped + 0x9C));
        if (!look) return 0;
        const uint32_t count = *reinterpret_cast<uint32_t*>(look + 0x160);
        if (count > kMostPieces) return 0;
        for (uint32_t i = 0; i < count; i++) {
            const uintptr_t entry = *reinterpret_cast<uintptr_t*>(look + 0x168 + i / 3 * 8) + i % 3 * 0x28;
            const uintptr_t what = *reinterpret_cast<uintptr_t*>(entry), record = *reinterpret_cast<uintptr_t*>(entry + 8);
            Piece& p = out[i];
            p = Piece{};
            p.item = *reinterpret_cast<uint32_t*>(what + 0x50);
            p.category = *reinterpret_cast<uint32_t*>(what + 0x54);
            for (int o = 0; record && p.item && o <= 0x20; o += 4)
                if (*reinterpret_cast<uint32_t*>(record + o) == p.item && *reinterpret_cast<uint8_t*>(record + o + 11) == 0xFF) {
                    memcpy(&p.key, reinterpret_cast<void*>(record + o), 12);
                    break;
                }
        }
        return static_cast<int>(count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

struct alignas(16) Key {
    uint8_t b[16] = {};
};

Key keyOf(Ped ped, const Piece& p) {
    Key k;
    memcpy(k.b, p.key.data(), 12);
    if (p.key[11] == 0xFF) return k;
    // Not in the game's record: the one it makes for this item on this body.
    const uint32_t body = *reinterpret_cast<uint32_t*>(*reinterpret_cast<uintptr_t*>(pedOf(ped) + 0x20) + 0x264);
    at<uint8_t*(uint8_t*, uint32_t, uint32_t, uint32_t)>(kKeyOf)(k.b, p.item, body != 0 && body != 0xF6A70676u, 0);
    k.b[10] = 0x0F;  // near and far
    return k;
}

void ask(const Key& k) {
    alignas(16) uint8_t out[16] = {};
    alignas(16) float pos[4] = {};
    const Call none[2] = {};
    at<void*(uint8_t*, const uint8_t*, uint32_t, const float*, const Call*, const Call*)>(kLoad)(out, k.b, 0, pos, &none[0], &none[1]);
}

uint32_t slotOf(uintptr_t ped) {
    const uintptr_t pool = *at<uintptr_t>(kPedPool);
    const uint32_t i = static_cast<uint32_t>((ped - *reinterpret_cast<uintptr_t*>(pool)) / *reinterpret_cast<uint32_t*>(pool + 8)) & 0x1FFFF;
    return ((*reinterpret_cast<uint32_t**>(pool + 0x28))[i] & 0xFFFE0000u) | i;
}

// The game makes it on its own time, puts it on the ped and frees it.
bool make(uintptr_t ped, uint32_t look) {
    const Slot slot{slotOf(ped), look, 0, {0, 0}};
    const Call made{&slot, g_game + kMade, g_game + kCopyMade, g_game + kNothing}, failed{&look, g_game + kFailed, g_game + kCopyFailed, g_game + kNothing};
    return at<uint8_t(uint32_t, uint8_t, const Call*, const Call*)>(kMake)(look, 1, &made, &failed) != 0;
}

struct alignas(16) Thing {  // of the inventory
    uint8_t b[128] = {};
    uint32_t get(int o) const { uint32_t v; memcpy(&v, b + o, 4); return v; }
    uint32_t item() const { return get(0x10); }
    uint32_t children() const { return get(0x38); }
    bool hasParent() const { return (get(0x14) | get(0x18) | get(0x1C) | get(0x20)) != 0; }
    Any id() const { return reinterpret_cast<Any>(b); }
};
bool child(int bag, const Thing& of, uint32_t i, Thing& out) {
    out = Thing{};
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_CHILD(bag, of.id(), static_cast<int>(i), reinterpret_cast<Any>(out.b)) != FALSE;
}

void equip(int bag, const std::array<uint64_t, 2>& id, bool on) {
    alignas(16) uint64_t copy[4] = {id[0], id[1], 0, 0};
    INVENTORY::_INVENTORY_EQUIP_ITEM_WITH_GUID(bag, reinterpret_cast<Any>(copy), on, 0);
}
int bagOf(Ped ped) { return INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(ped); }

std::shared_ptr<const Look> g_last;
double g_lookAgain = 0;

struct {
    const Look* to = nullptr;
    double since = 0, asked = -10, fine = 0, swapped = -10;
    int swaps = 0;
    bool given = false;
} g_going;

}  // namespace

bool install() {
    size_t size = 0;
    if (getGameVersion() != kBuild) return false;
    g_game = reinterpret_cast<uintptr_t>(getGameImage(&size));
    const struct { size_t at; const char* bytes; size_t n; } first[] = {
        {kPedOf, "\x56\x48\x83\xEC\x20\xE8", 6}, {kLookOf, "\x89\xC8\x25\x00\x00\x3E\x00\x3D", 8}, {kKeyOf, "\x56\x57\x55\x53\x48\x83\xEC\x28\x44\x89\xC0", 11},
        {kLoaded, "\x56\x57\x48\x83\xEC\x28\x48\x89\xCE", 9}, {kLoad, "\x56\x57\x48\x83\xEC\x78\x4C\x89\xC8", 9}, {kTie, "\x41\xB0\x02\xE9", 4},
        {kMake, "\x41\x56\x56\x57\x53\x48\x81\xEC", 8}, {kMade, "\x56\x57\x48\x83\xEC\x78\x44\x8B\x01", 9}, {kFill, "\x55\x41\x57\x41\x56\x41\x55\x41\x54", 9}};
    for (const auto& f : first)
        if (!g_game || size < 0xABBF000 || memcmp(at<void>(f.at), f.bytes, f.n) != 0) g_game = 0;
    return g_game != 0;
}

std::vector<Piece> pieces(Ped player) {
    std::vector<Piece> out;
    const uintptr_t ped = g_game ? pedOf(player) : 0;
    if (!ped) return out;
    static Piece all[kMostPieces];
    out.assign(all, all + readPieces(ped, all));
    return out;
}

std::vector<Owned> wardrobe(Ped player) {
    std::vector<Owned> out;
    const int bag = bagOf(player);
    if (bag == -1) return out;
    alignas(16) uint64_t none[4] = {}, id[4] = {};
    if (!INVENTORY::INVENTORY_GET_GUID_FROM_ITEMID(bag, reinterpret_cast<Any>(none), kWardrobe, kWardrobeSlot, reinterpret_cast<Any>(id))) return out;
    Thing root;
    for (int up = 0; up < 8; up++) {
        root = Thing{};
        if (!INVENTORY::INVENTORY_GET_INVENTORY_ITEM(bag, reinterpret_cast<Any>(id), reinterpret_cast<Any>(root.b), FALSE)) return out;
        if (!root.hasParent()) break;
        memcpy(id, root.b + 0x14, 16);
    }
    // Both characters' wardrobes are in there: the player's is the one with their body in it.
    const uint32_t body = static_cast<uint32_t>(PERSCHAR::VI_GET_PERSCHAR_CHARACTER_HASH(player)) == kLucia ? kWoman : kMan;
    Thing character, closet, t;
    for (uint32_t i = 0; i < root.children() && i < 64; i++) {
        if (!child(bag, root, i, character) || character.item() != kCharacter) continue;
        for (uint32_t j = 0; j < character.children() && j < 256; j++) {
            if (!child(bag, character, j, closet) || closet.item() != kWardrobe) continue;
            bool theirs = false;
            for (uint32_t n = 0; n < closet.children() && n < 8192; n++) {
                if (!child(bag, closet, n, t)) continue;
                if (t.item() == kMan || t.item() == kWoman) {
                    theirs = theirs || t.item() == body;
                    continue;  // never taken off
                }
                Owned o;
                o.item = t.item(), o.slot = t.get(0x24), o.worn = t.b[0x28] != 0;
                memcpy(o.id.data(), t.b, 16);
                out.push_back(o);
            }
            if (theirs) return out;
            out.clear();
        }
    }
    return out;
}

std::shared_ptr<const Look> read(Ped player, double t) {
    std::vector<Piece> now = pieces(player);
    if (now.empty()) return g_last;
    const bool changed = !g_last || now != g_last->pieces;
    if (!changed && (g_lookAgain == 0 || t < g_lookAgain)) return g_last;
    g_lookAgain = changed ? t + kSettle : 0;
    auto look = std::make_shared<Look>();
    look->pieces = std::move(now);
    for (const Owned& o : wardrobe(player)) if (o.worn) look->worn.push_back(o.id);
    return g_last = look;
}

void forget() {
    g_going = {};
    g_last = nullptr;
}

// The game dresses the character again a moment after this: goTo holds on until that is over.
static void goToWardrobe(Ped player, const Look& then) {
    const int bag = bagOf(player);
    const std::vector<Owned> all = wardrobe(player);
    const auto wanted = [&](const Owned& o) { return std::find(then.worn.begin(), then.worn.end(), o.id) != then.worn.end(); };
    for (const Owned& o : all) if (o.worn && !wanted(o)) equip(bag, o.id, false);
    for (const Owned& o : all) if (!o.worn && wanted(o)) equip(bag, o.id, true);
}

bool goTo(Ped player, const Look& then, double t) {
    if (!g_game || then.pieces.empty()) return true;
    if (g_going.to != &then) {
        g_going = {&then, t};
        goToWardrobe(player, then);
    }
    if (g_going.given) return true;
    const std::vector<Piece> now = pieces(player);
    if (now.empty()) return false;
    const auto in = [](const std::vector<Piece>& all, const Piece& p) { return std::find(all.begin(), all.end(), p) != all.end(); };
    std::vector<Key> on;
    bool ready = true;
    const bool again = t - g_going.asked >= kAsk;
    for (const Piece& p : then.pieces) {
        if (in(now, p)) continue;
        on.push_back(keyOf(player, p));
        if (at<uint8_t(const uint8_t*)>(kLoaded)(on.back().b)) continue;
        ready = false;
        if (again) ask(on.back());
    }
    if (again) g_going.asked = t;
    const bool same = on.empty() && std::all_of(now.begin(), now.end(), [&](const Piece& p) { return in(then.pieces, p); });
    if (!same) g_going.fine = 0;
    else if (g_going.fine == 0) g_going.fine = t;
    g_going.given = (same && t - g_going.fine >= kStays) || (g_going.swaps >= kMostSwaps && t - g_going.swapped >= kSwap) || t - g_going.since > kPatience;
    if (same || g_going.given) return g_going.given;
    if (!ready || t - g_going.swapped < kSwap) return false;  // all at once, or the player would stand there undressed
    for (const Piece& p : now) if (!in(then.pieces, p)) vh::invoke<void>(0xD91AA37E72B91618ull, player, p.item);
    for (const Key& k : on) {
        uint64_t low;
        uint32_t high;
        memcpy(&low, k.b, 8), memcpy(&high, k.b + 8, 4);
        _UNNAMED::VI_APPLY_ITEM_TO_PED(player, low, static_cast<int>(high), TRUE);
    }
    g_going.swaps++, g_going.swapped = t;
    return false;
}

bool wear(Ped player, const Owned& piece) {
    if (!g_game) return false;
    const int bag = bagOf(player);
    std::vector<uint32_t> items{piece.item};
    for (const Owned& o : wardrobe(player)) {
        if (!o.worn) continue;
        if (o.slot == piece.slot) equip(bag, o.id, false);
        else items.push_back(o.item);
    }
    equip(bag, piece.id, true);
    const uintptr_t ped = pedOf(player);
    uint32_t look = 0xFFFFFFFFu;
    uint8_t created = 0;
    at<uintptr_t(uint32_t*, uint8_t*, uint8_t)>(kNewLook)(&look, &created, 2);
    if ((look & 0xFFFF) == 0xFFFF || !at<uint8_t(uintptr_t, uint32_t)>(kTie)(ped, look)) return false;
    for (uint32_t i : items) {
        const uint32_t ref[2] = {i, 0};
        at<uintptr_t(uint32_t, uintptr_t, const uint32_t*, uintptr_t, uintptr_t, uint32_t)>(kFill)(look, ped, ref, 0, 0, 0);
    }
    return make(ped, look);
}

}  // namespace clothes
