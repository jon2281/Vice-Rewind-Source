// Vice Rewind, GPL-3.0. Keep the game's own attachment pose on a restored
// walker. The old impact frame may use a different hair/clothing skeleton.
#pragma once
namespace ped_return {
struct Guard {
    bool impact = false;
    void observe(bool down,bool dead) { impact |= down || dead; }
    template<class S>
    bool ownPose(bool player,bool revived,const S& s) const {
        return !player && (impact || revived) && !s.isVehicle && !s.isObject && !s.isProjectile &&
               !s.dead && !s.down && !s.flying && !s.freeFall && s.parachute<0 && !s.vehicle.valid();
    }
};
}
