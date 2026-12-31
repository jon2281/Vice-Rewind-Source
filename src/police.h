// What the police know of the player: the stars, and a record per force with the look, the car, the area and the level
// they search for. The records outlive the stars: they are the red ones.
#pragma once
#include "main.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace police {

constexpr size_t kLook = 0x10, kPairs = 0xC0, kLevel = 0xD0, kRecordEnd = 0x118;  // of a record
constexpr size_t kSightings = 3, kSighting = 0x1E0, kSeenFrom = 0x20, kSeenTo = 0x130;  // of the chase going on

struct Record {
    uint32_t force = 0;
    std::array<uint8_t, kRecordEnd> bytes{};
};
struct Known {
    int stars = 0, score = 0;
    bool inSight = false;  // a policeman had the player before his eyes
    std::vector<Record> records;
    std::array<uint8_t, kSightings * (kSeenTo - kSeenFrom)> seen{};
};

bool install();
std::shared_ptr<const Known> read(Ped player);  // null when the game can't be read
int level(const Record& r);                                          // 1 to 6, 0: over
void forget();                                                       // the next goTo starts afresh
bool goTo(Ped player, const Known& then);                            // a step towards it; true once there

}  // namespace police
