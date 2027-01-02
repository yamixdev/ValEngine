#include "game/drills/instincts.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float kView = .96f;  // half of what a bot sees ahead, in radians, as in Bots::watch
    float away(const Vec3& v) { return std::sqrt(dot(v, v)); }
}

float headLevel(const World& world, const Vec3& eyes, float yaw) {
    constexpr float kFrom = 400, kEach = 200, kUntil = 2600, kBelow = 900;
    const Vec3 ahead{std::cos(yaw), std::sin(yaw), 0};
    float pitch = 0;
    for (float d = kFrom; d <= kUntil; d += kEach) {
        const Vec3 over = eyes + ahead * d;
        if (!world.isOpen(eyes, over)) break;
        const RayHit ground = world.raycast(over, over - Vec3{0, 0, kBelow});
        if (!ground.found) continue;
        const Vec3 head = over + Vec3{0, 0, Instincts::kEyes - kBelow * ground.t};
        if (world.isOpen(eyes, head)) pitch = std::atan2(head.z - eyes.z, d);
    }
    return pitch;
}

std::optional<Vec3> comesOut(const World& world, const Vec3& eyes, const Vec3& heard) {
    constexpr float kEach = 60, kMost = 480;
    if (world.isOpen(eyes, heard)) return heard;
    const float g = std::atan2(heard.y - eyes.y, heard.x - eyes.x);
    const Vec3 right{-std::sin(g), std::cos(g), 0};
    for (float off = kEach; off <= kMost; off += kEach)
        for (float side : {1.f, -1.f}) {
            const Vec3 p = heard + right * (off * side);
            // somewhere it can walk to from there, not on the other side of a wall
            if (world.isOpen(eyes, p) && !world.raycast(heard, p, true).found) return p;
        }
    return {};
}

Vec3 towards(const World& world, const Vec3& eyes, const Vec3& heard) {
    constexpr float kEach = .21f, kOpen = 450, kLooks = 900;  // radians; cm
    constexpr int kTries = 5;
    const float g = std::atan2(heard.y - eyes.y, heard.x - eyes.x);
    const auto along = [&](float yaw) { return eyes + Vec3{std::cos(yaw), std::sin(yaw), 0} * kLooks; };
    for (int k = 0; k <= kTries; k++)
        for (float side : {1.f, -1.f}) {
            const Vec3 to = along(g + side * float(k) * kEach);
            if (const RayHit wall = world.raycast(eyes, to); !wall.found || wall.t * kLooks > kOpen) return to;
        }
    return along(g);
}

void Instincts::begin(std::mt19937& rng) {
    std::uniform_real_distribution<float> u(0, 1);
    *this = {};
    ducks_ = u(rng) < .3f;
    side_ = u(rng) < .5f ? 1.f : -1.f;
    every_ = .22f + .2f * u(rng);
    slow_ = .18f + .3f * u(rng);
    keen_ = u(rng) < .6f;
    step_ = rng() % 16;
}

// Where the player would come into sight from the place they should be in: that place, the corner of the way from it to here, or the
// opening nearest to it. Empty when it is behind a wall on the side the bot already watches, with nothing better to look at.
std::optional<Vec3> Instincts::opening(const Awareness& mind, const Vec3& eyes, float yaw) const {
    constexpr float kFar = 5000, kWide = 1.9f;  // cm; radians: a corner farther to the side than this says little of where they are
    const World& world = mind.world();
    const Vec3 up{0, 0, kEyes}, at = mind.ways().at(place_) + up;
    if (const auto beside = comesOut(world, eyes, at)) return beside;
    const auto side = [&](const Vec3& p) { return std::atan2(p.y - eyes.y, p.x - eyes.x); };
    const auto apart = [](float a, float b) { return std::fabs(std::remainder(a - b, 6.2831853f)); };
    for (int i : mind.ways().route(place_, mind.ways().nearest(eyes - up), kFar))
        if (const Vec3 p = mind.ways().at(i) + up; away(p - eyes) > 200 && apart(side(p), side(at)) < kWide && world.isOpen(eyes, p)) return p;
    if (apart(side(at), yaw) < kView) return {};
    return towards(world, eyes, at);
}

void Instincts::watch(Bot& b, const Awareness& mind, const Vec3& eyes, float yaw, float pitch, bool looks) {
    constexpr float kFar = 3500, kFloor = 450, kClose = 1400, kTold = .25f, kMoves = 60;  // cm; kTold: seconds more to hear it from another one
    const Awareness::News* news = looks ? mind.news() : nullptr;
    if (!news) {
        aim_.reset();
        noticed_.reset();
        pending_ = knows_;
        aimedAt_ = place_ = -1;
    } else if (news->number != pending_ && news->number != knows_) {
        const Vec3 d = news->at - eyes;
        const bool hears = away(d) < news->reach && std::fabs(d.z) < kFloor;
        // one of the steps after the other does not make it start over
        if (pending_ == knows_) turnsIn_ = hears ? slow_ : slow_ + kTold;
        pending_ = news->number;
    }
    if (news && pending_ != knows_ && (turnsIn_ -= kStep) <= 0) {
        knows_ = pending_;
        const float far = away(news->at - eyes);
        const bool ahead = std::fabs(std::remainder(std::atan2(news->at.y - eyes.y, news->at.x - eyes.x) - yaw, 6.2831853f)) < kView;
        if (far < kFar && (keen_ || ahead || far < kClose || (news->kind != Awareness::Steps && news->kind != Awareness::Seen))) {
            noticed_ = news->kind;
            place_ = mind.expected();
            step_ = 15;
        }
    }
    if (++step_ % 16 == 0 && news && place_ >= 0) {
        place_ = mind.expected(place_);
        if (place_ < 0) aim_.reset(), aimedAt_ = -1;
        else if (place_ != aimedAt_ || away(eyes - aimedFrom_) > kMoves) {
            aim_ = opening(mind, eyes, yaw);
            aimedAt_ = place_;
            aimedFrom_ = eyes;
        }
    }
    if (!aim_) {
        b.faces = yaw;
        b.nods = pitch;
        return;
    }
    const Vec3 d = *aim_ - eyes;
    b.faces = std::atan2(d.y, d.x);
    b.nods = std::atan2(d.z, std::max(60.f, std::hypot(d.x, d.y)));
}

void Reaction::step(const Bot& b, const Awareness& mind, Instincts& instincts, bool leaves, const std::optional<Vec3>& home, float dt, std::mt19937& rng) {
    constexpr float kLosesIt = .35f, kNear = 2600;  // seconds; cm of walking to where they should be
    const auto between = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
    auto news = instincts.noticed();
    if (b.fights()) {
        sawIt_ = true;
        lost_ = 0;
        if (does_ == Holds) left_ = std::max(left_, .8f);
        return;
    }
    if (sawIt_ && (lost_ += dt) > kLosesIt) sawIt_ = false, news = Awareness::Seen;
    if (does_ == Holds && (left_ -= dt) <= 0) {
        does_ = Nothing;
        if (away_ && home) {
            const float yaw = b.yaw;
            does_ = run_.begin(mind.ways().walk(mind.world(), b.j.pos, *home), yaw) ? Returns : Nothing;
        }
    }
    if (does_ == Goes && (run_.there() || run_.stuck())) hold(between(1, 2.5f));
    if (does_ == Returns && (run_.there() || run_.stuck())) does_ = Nothing, away_ = false;
    if (!news || !b.j.onGround || *news == Awareness::Defuse) return;
    // of each 100, by kind of news: how many go for it, and how many wait for them where they are
    struct Share { int goes, holds; };
    constexpr Share kShares[] = {{8, 40}, {12, 45}, {0, 0}, {32, 40}, {50, 32}};
    const Share share = kShares[*news];
    const int place = mind.expected(instincts.place()), roll = int(rng() % 100);
    if (place < 0) return;
    if (leaves && roll < share.goes) {
        const Vec3 at = mind.ways().at(place), d = at - b.j.pos;
        if (SpikeRun run; run.begin(mind.ways().walk(mind.world(), b.j.pos, at, kNear), std::atan2(d.y, d.x))) {
            run_ = run;
            does_ = Goes;
            away_ = true;
            return;
        }
    }
    if (does_ != Goes && roll < share.goes + share.holds && std::hypot(mind.ways().at(place).x - b.j.pos.x, mind.ways().at(place).y - b.j.pos.y) < kNear) hold(between(.8f, 2.4f));
}

Command Reaction::move(const Bot& b, float dt) {
    if (does_ == Goes || does_ == Returns) return run_.move(b, dt);
    Command c;
    c.yaw = b.yaw;
    return c;
}

Command Instincts::fight(const Bot& b, const World& world, bool crouched, float dt) {
    constexpr float kStops = .13f, kRoom = 95, kAhead = 75;  // seconds before the next shot; cm to each side; and to look for a wall or an edge
    Command c;
    c.yaw = b.yaw;
    if (!began_) began_ = true, from_ = b.j.pos, since_ = 0;
    c.crouch = crouched || (ducks_ && b.shooting && b.nShot > 1);
    if (crouched || b.shooting || b.nShot == 0 || b.wait < kStops) return c;
    since_ += dt;
    const Vec3 right{-std::sin(b.yaw), std::cos(b.yaw), 0}, d = b.j.pos - from_;
    const float off = d.x * right.x + d.y * right.y;
    if (since_ > every_ || off * side_ > kRoom) {
        if (off * side_ > 0) side_ = -side_;
        since_ = 0;
    }
    if (++step_ % 8 == 0 || since_ == 0) {
        const auto open = [&](float side) {
            const Vec3 p = b.j.pos + right * (side * kAhead), low{0, 0, 40}, chest{0, 0, 100};
            return !world.raycast(b.j.pos + chest, p + chest, true).found && !world.raycast(b.j.pos + low, p + low, true).found
                && world.raycast(p + low, p - low, true).found;
        };
        blocked_ = !open(side_);
        if (blocked_ && open(-side_)) side_ = -side_, since_ = 0, blocked_ = false;
    }
    if (!blocked_) c.side = side_;
    return c;
}
