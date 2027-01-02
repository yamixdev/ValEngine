// The weapon with a skin in the place of the common one of a body: which way it is turned.
#include "game/weapons/same_axes.h"
#include <cmath>
#include <cstdio>

static int failures = 0;
static void check(const char* what, bool ok) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}
static bool close(const Vec3& a, const Vec3& b) { return dot(a - b, a - b) < 1e-4f; }

using Pairs = std::vector<std::pair<Vec3, Vec3>>;

int main() {
    // root, muzzle, magazine and sight of a rifle that points along x
    const Vec3 rifle[] = {{1, 0, 2}, {60, 0, 9}, {18, 0, -4}, {12, 0, 14}};
    const auto turnedBy = [&](const Matrix& m) {
        Pairs r;
        for (const Vec3& p : rifle) r.push_back({p, transformPoint(p, m)});
        return r;
    };
    const auto fits = [&](const Pairs& bones) {
        const Matrix m = sameAxes(bones);
        bool all = !isMirrored(m);
        for (const auto& [a, b] : bones) all &= close(transformPoint(a, m), b);
        return all;
    };
    check("without bones, it stays as it is", close(transformPoint({1, 2, 3}, sameAxes({})), {1, 2, 3}));
    check("with only the root, it moves to it and does not turn", close(transformPoint({2, 2, 3}, sameAxes({{{1, 2, 3}, {5, 5, 5}}})), {6, 5, 5}));
    check("the same axes", fits(turnedBy(matrix({{}, {}, {1, 1, 1}}))));
    check("the same axes, in another place", fits(turnedBy(matrix({{}, {3, -2, 7}, {1, 1, 1}}))));
    // the socket of the hands turns it this way
    check("on the axes of the socket", fits(turnedBy(matrix({{.5f, -.5f, .5f, .5f}, {4, 0, 1}, {1, 1, 1}}))));
    const float h = std::sqrt(.5f);
    bool every = true;
    for (const Quat& a : {Quat{}, Quat{h, 0, 0, h}, Quat{1, 0, 0, 0}, Quat{-h, 0, 0, h}})
        for (const Quat& b : {Quat{}, Quat{0, 0, h, h}, Quat{0, 0, 1, 0}, Quat{0, 0, -h, h}, Quat{0, h, 0, h}, Quat{0, -h, 0, h}})
            every &= fits(turnedBy(matrix({normal(b * a), {1, 2, 3}, {1, 1, 1}})));
    check("any of the 24 ways", every);

    Pairs moved = turnedBy(matrix({{0, 0, h, h}, {}, {1, 1, 1}}));
    moved[1].second = moved[1].second + Vec3{1.5f, -.5f, 1};
    moved.push_back({{0, 0, 0}, {300, -200, 90}});  // kept far away in one of the two
    const Matrix m = sameAxes(moved);
    check("bones that do not quite coincide do not tilt it", close(transformPoint(rifle[2], m), moved[2].second));
    check("a second magazine beside the first is of the weapon", isTogether({18, 0, -4}, {18, 5, -6}));
    check("a spare one kept under the view is not", !isTogether({18, 0, -4}, {-10, 20, -60}));
    return failures;
}
