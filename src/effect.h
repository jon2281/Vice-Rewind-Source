// What a rewind looks like: "sandevistan" (a trail of coloured copies of the player in a tinted world), "basique" (the
// blue tape look) or "aucun". Read from Rewind-effet.txt beside the plugin at each rewind. Nothing here touches the rewind itself.
#pragma once
#include "timeline.h"

#include <string>

namespace effect {

enum class Kind { None, Basic, Sandevistan };
// Only the coloured effect needs the Present callback. Do not allocate
// copies of people or vehicles if the host cannot draw them.
constexpr Kind effectiveKind(Kind selected, int presentId) noexcept {
    return selected==Kind::Sandevistan && presentId<=0 ? Kind::Basic : selected;
}
constexpr bool allowPool(Kind selected,int presentId,int count) noexcept {
    return effectiveKind(selected,presentId)==Kind::Sandevistan && count>0;
}
struct Settings {
    Kind kind = Kind::Sandevistan;
    uint32_t world = 0x00FF60, from = 0x2090FF, middle = 0x20E0E0, to = 0x40FF80;  // RRGGBB; the copies' from the nearest to the farthest
    float worldStrength = 0.75f, spacing = 0.45f, life = 1.6f;  // 0 to 1, metres, seconds
    int copies = 8;
    bool rainbow = false;
};
constexpr int kMostCopies = 16;
constexpr float kNear = 0.05f;  // the game's near plane: its depth is this over the metres ahead (measured in game)
Settings parse(const std::string& text);

void install(HMODULE module);
void uninstall();
void clearTrail();
void makeCopies();  // a script of its own: makes the copies, never returns
void begin();  // a rewind starts
void end();    // and ends: the trail fades by itself
Kind kind();
bool owns(const Entity& e);  // one of the copies: never recorded
// The rewind shows the world through a camera of its own, set to this in this frame: the game may still tell of another one.
void seeFrom(const Vector3& pos, const Vector3& rot, float fov);
// Every frame, before poses::show(). THEN and CAR: the player and what they sat in as shown by the rewind, null when none.
void frame(Ped player, const State* then, const State* car, double dt);

}  // namespace effect
