// When the player's feet make noise: a step at each pace of the run, the jump and the landing. Walking and crouching are silent,
// and so is a jump from either (UFootstepsComponent::OnJump). Any landing from high enough is heard.
#pragma once
#include "game/player/movement.h"

enum class Foot { None, Run, Jump, Land };

class Footsteps {
public:
    float pace = .3f;  // seconds between two steps, read from the run of the game
    float landing = 105;  // height of the fall from which the landing makes noise, read from the game
    Foot step(const Player& before, const Player& now, const Command& asked, const MovementSettings& settings, float dt);
private:
    float bank_ = 0;  // time running since the last step
};
