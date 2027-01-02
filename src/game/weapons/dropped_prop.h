// Cosmetic magazine motion. It uses the actual mesh bounds (including its
// local pivot offset) and the existing world ray query, not player physics.
#pragma once
#include "engine/render/skeleton.h"

inline Matrix spinDroppedProp(Matrix m, Vec3 axis, float angle) {
    const float sn = std::sin(angle), cs = std::cos(angle);
    for (int l = 0; l < 3; ++l) {
        const Vec3 v{m[l * 4], m[l * 4 + 1], m[l * 4 + 2]};
        const Vec3 r = v * cs + cross(axis, v) * sn + axis * (dot(axis, v) * (1 - cs));
        m[l * 4] = r.x;
        m[l * 4 + 1] = r.y;
        m[l * 4 + 2] = r.z;
    }
    return m;
}

struct DroppedSupport {
    bool resting = false;
    int part = -1;
    World::PartPose pose;
};

// Bound rotation per sweep. Sweeping the corners as well as the centre
// prevents a long or off-centre magazine from sinking to its bone/pivot.
inline void stepDroppedProp(Matrix& m, Vec3& vel, Vec3 axis, float& spin, DroppedSupport& support,
    const Box& bounds, float dt, const World& world) {
    if (dt <= 0) return;
    if (support.resting) {
        if (support.part < 0) return;
        World::PartPose pose;
        if (world.partPose(support.part, pose) && pose.by.z >= support.pose.by.z) {
            const auto& old = support.pose;
            const float cs = pose.cos * old.cos + pose.sin * old.sin;
            const float sn = pose.sin * old.cos - pose.cos * old.sin;
            if (pose.cos != old.cos || pose.sin != old.sin) {
                const Vec3 p{m[12], m[13], m[14]};
                const Vec3 from = p - old.by - old.hinge;
                const Vec3 to = Vec3{from.x * cs - from.y * sn, from.x * sn + from.y * cs, from.z} + pose.hinge + pose.by;
                m = spinDroppedProp(m, {0, 0, 1}, std::atan2(sn, cs));
                m[12] = to.x; m[13] = to.y; m[14] = to.z;
            } else {
                const Vec3 move = pose.by - old.by;
                m[12] += move.x; m[13] += move.y; m[14] += move.z;
            }
            support.pose = pose;
            return;
        }
        support = {};  // broken or descending platform: fall to the next surface
    }
    constexpr float kMaxSweepSeconds = 1.f / 30, kClearance = .05f;
    const Vec3 middle = (bounds.min + bounds.max) * .5f;
    while (!support.resting && dt > 1e-6f) {
        const float h = std::min(dt, kMaxSweepSeconds);
        dt -= h;
        const Vec3 motion = (vel - Vec3{0, 0, 490 * h}) * h;
        vel.z -= 980 * h;
        const Matrix next = spinDroppedProp(m, axis, spin * h);
        RayHit nearest;
        Vec3 contact;
        for (int i = 0; i <= 8; ++i) {
            const Vec3 p = i == 8 ? middle : Vec3{i & 1 ? bounds.max.x : bounds.min.x,
                i & 2 ? bounds.max.y : bounds.min.y, i & 4 ? bounds.max.z : bounds.min.z};
            const Vec3 from = transformPoint(p, m), to = transformPoint(p, next) + motion;
            const RayHit hit = world.raycast(from, to);
            if (hit.found && hit.t < nearest.t) {
                nearest = hit;
                contact = from + (to - from) * hit.t;
            }
        }
        m = spinDroppedProp(m, axis, spin * h * nearest.t);
        m[12] += motion.x * nearest.t;
        m[13] += motion.y * nearest.t;
        m[14] += motion.z * nearest.t;
        if (!nearest.found) continue;

        // Correct for the curved motion of a spinning corner, and leave all
        // eight corners on the near side of the contacted plane.
        float closest = 1e30f;
        for (int i = 0; i < 8; ++i) {
            const Vec3 p{i & 1 ? bounds.max.x : bounds.min.x, i & 2 ? bounds.max.y : bounds.min.y,
                i & 4 ? bounds.max.z : bounds.min.z};
            closest = std::min(closest, dot(transformPoint(p, m) - contact, nearest.n));
        }
        const Vec3 correction = nearest.n * std::max(kClearance - closest, 0.f);
        m[12] += correction.x;
        m[13] += correction.y;
        m[14] += correction.z;
        if (nearest.n.z > .45f) {
            support = {true, nearest.part};
            if (support.part >= 0) world.partPose(support.part, support.pose);
            vel = {};
        } else {
            // A wall/ceiling contact should not freeze a magazine in mid-air.
            vel = vel - nearest.n * std::min(dot(vel, nearest.n), 0.f);
        }
        spin = 0;
    }
}
