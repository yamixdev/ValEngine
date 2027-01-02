// How a model goes in the place of another that was made on other axes.
#pragma once
#include "engine/render/skeleton.h"
#include <utility>
#include <vector>

// The weapon of the hands and the one of a body are two models of the same thing, and each may point its own way. Of the 24 ways of
// turning one by right angles, the one that puts the bones both have (from, to) closest. The first pair, the root, always coincides.
// A bone that is somewhere else in one of them, such as a spare magazine, counts only up to kFar.
inline Matrix sameAxes(const std::vector<std::pair<Vec3, Vec3>>& bones) {
    constexpr float kFar = 20, kClearly = 1;  // cm, and its square: with nothing to choose by, it does not turn
    Matrix best{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (bones.empty()) return best;
    const auto [from, to] = bones[0];
    const auto apart = [&](const Matrix& turn) {
        float sum = 0;
        for (const auto& [a, b] : bones) {
            const Vec3 d = transformPoint(a - from, turn) - (b - to);
            sum += std::min(dot(d, d), kFar * kFar);
        }
        return sum;
    };
    float least = apart(best);
    for (size_t x = 0; x < 3; x++)
        for (size_t side = 1; side < 3; side++)
            for (int signs = 0; signs < 4; signs++) {
                const size_t y = (x + side) % 3, z = 3 - x - y;
                const float sx = signs & 1 ? -1.f : 1.f, sy = signs & 2 ? -1.f : 1.f;
                Matrix turn{};
                turn[x] = sx;
                turn[4 + y] = sy;
                turn[8 + z] = (side == 1 ? 1.f : -1.f) * sx * sy;  // never a mirror
                turn[15] = 1;
                if (const float d = apart(turn); d < least - kClearly) least = d, best = turn;
            }
    const Vec3 moved = to - transformPoint(from, best);
    best[12] = moved.x;
    best[13] = moved.y;
    best[14] = moved.z;
    return best;
}

inline Vec3 placeOn(const Matrix& m) { return {m[12], m[13], m[14]}; }
// Two pieces of the same weapon, and not one of them kept aside.
inline bool isTogether(const Vec3& a, const Vec3& b) {
    constexpr float kNear = 20;  // cm
    return dot(a - b, a - b) < kNear * kNear;
}
