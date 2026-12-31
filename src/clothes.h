// What the player wears: the pieces on the model, and which clothes of the wardrobe count as worn (the game dresses the
// character from those later on).
#pragma once
#include "main.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace clothes {

struct Piece {
    uint32_t item = 0, category = 0;
    std::array<uint8_t, 12> key{};  // what the game loads it by; zeros: not known
    bool operator==(const Piece& o) const { return item == o.item && category == o.category; }
};
struct Owned {
    uint32_t item = 0, slot = 0;
    std::array<uint64_t, 2> id{};
    bool worn = false;
};
struct Look {
    std::vector<Piece> pieces;
    std::vector<std::array<uint64_t, 2>> worn;
};

bool install();
std::vector<Piece> pieces(Ped ped);                       // empty when the game can't be read
std::vector<Owned> wardrobe(Ped ped);
std::shared_ptr<const Look> read(Ped player, double t);   // the same pointer for as long as nothing changes
void forget();                                            // the next goTo starts afresh
bool goTo(Ped player, const Look& then, double t);        // a step towards it; true once there, or given up
bool wear(Ped player, const Owned& piece);                // the test bench: as the game does at a wardrobe

}  // namespace clothes
