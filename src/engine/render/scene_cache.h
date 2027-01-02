// CPU-side cache keys and piece-change rules; independent of the graphics API.
#pragma once
#include <cstddef>
#include "engine/physics/collision.h"
#include <cstring>

struct SceneChange {
    float up = 0, turn = 0;  // radians about the axis through the pivot
    Vec3 pivot{}, axis{}, by{};
    bool gone = false, glows = false;
    Vec3 glow{};
};

inline bool sceneSameVector(const Vec3& a, const Vec3& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

inline bool sceneSameGeometry(const SceneChange& a, const SceneChange& b) {
    return a.up == b.up && a.turn == b.turn && a.gone == b.gone && sceneSameVector(a.by, b.by)
        && (!b.turn || (sceneSameVector(a.pivot, b.pivot) && sceneSameVector(a.axis, b.axis)));
}

inline bool sceneShadowChanges(bool castsShadow, const SceneChange& a, const SceneChange& b) {
    // The shadow pass reads only live opaque/masked geometry, not glow.
    return castsShadow && (!a.gone || !b.gone) && !sceneSameGeometry(a, b);
}

class SceneVisibilityKey {
public:
    bool matches(const float vp[16], const Vec3& eye, float width) const {
        return valid_ && width_ == width && sceneSameVector(eye_, eye) && !std::memcmp(vp_, vp, sizeof vp_);
    }
    void remember(const float vp[16], const Vec3& eye, float width) {
        std::memcpy(vp_, vp, sizeof vp_);
        eye_ = eye;
        width_ = width;
        valid_ = true;
    }
    void invalidate() { valid_ = false; }
private:
    bool valid_ = false;
    float width_ = 0, vp_[16]{};
    Vec3 eye_;
};
