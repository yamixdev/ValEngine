// Detached magazine motion, without D3D or loaded assets.
#include "game/weapons/dropped_prop.h"
#include <cstdio>

static int failures = 0;
static void check(const char* label, bool ok) {
    std::printf("%s %s\n", ok ? "ok" : "FAIL", label);
    failures += !ok;
}

struct Prop {
    Matrix at = matrix({{}, {0, 0, 100}, {.7f, .7f, .7f}});
    Vec3 vel{};
    Vec3 axis{0, 1, 0};
    float spin = 2;
    DroppedSupport support;
    Box bounds{{-2, -3, -15}, {2, 3, 5}};
    void step(float dt, const World& world) {
        stepDroppedProp(at, vel, axis, spin, support, bounds, dt, world);
    }
    float lowest(Vec3 n = {0, 0, 1}) const {
        float low = 1e30f;
        for (int i = 0; i < 8; ++i) {
            const Vec3 p{i & 1 ? bounds.max.x : bounds.min.x,
                i & 2 ? bounds.max.y : bounds.min.y, i & 4 ? bounds.max.z : bounds.min.z};
            low = std::min(low, dot(transformPoint(p, at), n));
        }
        return low;
    }
};

int main() {
    World floor;
    floor.add(Box{{-1000, -1000, -10}, {1000, 1000, 0}});
    floor.prepare();

    Prop a;
    for (int i = 0; i < 90; ++i) a.step(1.f / 120, floor);
    check("off-centre spinning magazine lands using mesh bounds", a.support.resting && a.lowest() >= 0 && a.lowest() < .2f);
    const Matrix landed = a.at;
    a.step(.8f, floor);
    check("settled magazine does not spin, drift or sink", a.at == landed && dot(a.vel, a.vel) == 0 && a.spin == 0);

    Prop b;
    b.vel.z = -1500;
    b.step(.5f, floor);
    check("large frame interval does not tunnel", b.support.resting && b.lowest() >= 0 && b.lowest() < .2f);

    World steps = floor;
    // Rebuild the world query after adding the raised step.
    steps.add(Box{{10, -100, 0}, {100, 100, 30}});
    steps.prepare();
    Prop c;
    c.at[12] = 50;
    c.bounds = {{-1, -8, -4}, {1, 8, 1}};
    c.step(.8f, steps);
    check("different mesh bounds land on raised step, not global floor", c.support.resting && c.lowest() >= 30 && c.lowest() < 30.2f);

    World slope;
    const Vec3 p{-200, -200, -50}, q{200, -200, 50}, r{200, 200, 50}, s{-200, 200, -50};
    slope.add(p, q, r);
    slope.add(p, r, s);
    slope.prepare();
    Prop d;
    d.vel = {40, 0, -20};
    d.step(.8f, slope);
    const Vec3 n = Vec3{-.25f, 0, 1} * (1 / std::sqrt(1.0625f));
    check("slope contact keeps all bounds above tilted plane", d.support.resting && d.lowest(n) >= 0 && d.lowest(n) < .2f);

    World wall = floor;
    wall.add(Box{{30, -100, 0}, {40, 100, 150}});
    wall.prepare();
    Prop e;
    e.vel.x = 300;
    e.step(.8f, wall);
    check("wall contact does not stop falling and does not cross wall", e.support.resting && e.lowest() >= 0
        && e.lowest({-1, 0, 0}) >= -30);

    Prop f;
    const Matrix initial = f.at;
    World empty;
    f.step(0, empty);
    check("paused draw does not move the prop", f.at == initial);
    f.step(.1f, empty);
    check("empty world preserves airborne motion", !f.support.resting && f.at[14] < initial[14] && f.vel.z < 0);
    World moving = floor;
    moving.add({-100, -100, 30}, {100, -100, 30}, {0, 100, 30}, 0, 0, 0);
    moving.partReaches(0, {30, 20, 12});
    moving.partTurns(0, {});
    moving.prepare();
    Prop g;
    g.step(.8f, moving);
    check("remembers a movable stair", g.support.resting && g.support.part == 0 && g.lowest() >= 30);
    moving.movePart(0, 12, false);
    g.step(.01f, moving);
    check("rides a rising support", g.lowest() >= 42 && g.lowest() < 42.2f);
    const float px = g.at[12], py = g.at[13];
    moving.movePart(0, {30, 20, 12}, false, 1.57079633f);
    g.step(.01f, moving);
    check("rides a translating and rotating support", std::abs(g.at[12] - (30 - py)) < .001f
        && std::abs(g.at[13] - (20 + px)) < .001f && g.lowest() >= 42);
    moving.movePart(0, {30, 20, 12}, true, 1.57079633f);
    g.step(.01f, moving);
    check("falls after the support breaks", !g.support.resting && g.vel.z < 0);
    g.step(.5f, moving);
    check("lands on the static floor below", g.support.resting && g.lowest() >= 0 && g.lowest() < .2f);
    return failures != 0;
}
