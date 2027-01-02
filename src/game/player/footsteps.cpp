#include "game/player/footsteps.h"

Foot Footsteps::step(const Player& before, const Player& now, const Command& c, const MovementSettings& a, float dt) {
    if (before.onGround != now.onGround) {
        bank_ = pace / 2;
        if (now.onGround) return now.peakFeet - now.pos.z >= landing ? Foot::Land : Foot::None;
        const bool quiet = c.walk || c.crouch || before.height < (a.height + a.crouchedHeight) / 2;
        return now.vel.z > 0 && !quiet ? Foot::Jump : Foot::None;
    }
    // The files do not say from which speed on it is a run: halfway between walking and running is our choice, and so is the first
    // step coming in half the time.
    const bool runs = now.onGround && now.height > (a.height + a.crouchedHeight) / 2
        && horizontalSpeed(now) > a.maxSpeed * a.weaponFactor * (1 + a.walkFactor) / 2;
    if (!runs) {
        bank_ = pace / 2;
        return Foot::None;
    }
    bank_ += dt;
    if (bank_ < pace) return Foot::None;
    bank_ -= pace;
    return Foot::Run;
}
