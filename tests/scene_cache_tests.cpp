#include "engine/render/scene_cache.h"
#include "engine/render/occlusion.h"
#include <cstdio>

static int failures = 0;
static void check(const char* name, bool pass) {
    std::printf("%s %s\n", pass ? "ok" : "FAIL", name);
    failures += !pass;
}

int main() {
    SceneChange loaded;
    SceneChange moved{.up = 25}, gone{.gone = true}, glow{.glows = true, .glow = {1, 0, 0}};
    check("noncaster movement does not invalidate shadow", !sceneShadowChanges(false, loaded, moved));
    check("opaque/masked caster movement invalidates shadow", sceneShadowChanges(true, loaded, moved));
    check("caster glow-only update preserves shadow", !sceneShadowChanges(true, loaded, glow));
    check("caster disappearance invalidates shadow", sceneShadowChanges(true, loaded, gone));
    check("caster reappearance invalidates shadow", sceneShadowChanges(true, gone, loaded));
    SceneChange goneMoved = gone;
    goneMoved.up += 25;
    check("already absent caster movement preserves shadow", !sceneShadowChanges(true, gone, goneMoved));
    check("absent caster reappearing at a new position invalidates shadow", sceneShadowChanges(true, goneMoved, moved));

    SceneChange rotated{.turn = .5f, .axis = {0, 0, 1}};
    SceneChange pivoted = rotated;
    pivoted.pivot = {10, 0, 0};
    check("rotating piece pivot changes geometry", !sceneSameGeometry(rotated, pivoted));
    check("rotating caster pivot invalidates shadow", sceneShadowChanges(true, rotated, pivoted));
    pivoted = rotated;
    pivoted.axis = {0, 1, 0};
    check("rotation axis changes geometry at unchanged angle", !sceneSameGeometry(rotated, pivoted));
    SceneChange stationary = loaded;
    stationary.pivot = {10, 0, 0};
    check("inactive rotation pivot does not change geometry", sceneSameGeometry(loaded, stationary));

    const Vec3 eye{};
    const float vp[16] = {0, 1, 0, 0, 0, 0, 16.f / 9, 0, 0, 0, 0, 5, 1, 0, 0, 0};
    SceneVisibilityKey key;
    check("initial key misses", !key.matches(vp, eye, 640));
    Occlusion solver;
    solver.addPiece({});
    const std::vector<TurnedBox> boxes = {{{1000, 0, 0}, {{.3f, 0, 0}, {0, .3f, 0}, {0, 0, .3f}}}};
    std::vector<char> shown(1, 1);
    solver.hide(vp, eye, 640, boxes, shown);
    check("small box below half pixel at width 640 is culled", !shown[0]);
    key.remember(vp, eye, 640);
    check("same width and camera reuse visibility", key.matches(vp, eye, 640));
    check("width-only change invalidates cached culling", !key.matches(vp, eye, 1920));
    if (!key.matches(vp, eye, 1920)) {
        shown.assign(1, 1);
        solver.hide(vp, eye, 1920, boxes, shown);
        key.remember(vp, eye, 1920);
    }
    check("same camera and box visible after switching width to 1920", shown[0] == 1);
    check("new width reused on next frame", key.matches(vp, eye, 1920));
    check("eye change causes miss", !key.matches(vp, {1, 0, 0}, 1920));
    float other[16];
    std::memcpy(other, vp, sizeof other);
    other[1] = 2;
    check("camera matrix change causes miss", !key.matches(other, eye, 1920));
    key.invalidate();
    check("piece geometry invalidation causes miss", !key.matches(vp, eye, 1920));

    return failures != 0;
}
