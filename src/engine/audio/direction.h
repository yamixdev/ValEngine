// Where a sound comes from for whoever hears it.
#pragma once
#include "engine/physics/collision.h"
#include <algorithm>
#include <cmath>

// Each part from -1 to 1, with the head turned and tilted as the camera. All 0: from nowhere, as the sounds of the player.
struct Direction {
    float right = 0, up = 0, ahead = 0;
    Vec3 at{};  // the place itself, for when the head turns while it sounds
};

inline Direction directionTo(const Vec3& from, const Vec3& ear, float yaw, float pitch) {
    const Vec3 d = from - ear;
    const float n = std::max(1.f, std::sqrt(dot(d, d))), flat = d.x * std::cos(yaw) + d.y * std::sin(yaw);
    return {(-d.x * std::sin(yaw) + d.y * std::cos(yaw)) / n, (d.z * std::cos(pitch) - flat * std::sin(pitch)) / n,
        (flat * std::cos(pitch) + d.z * std::sin(pitch)) / n, from};
}
