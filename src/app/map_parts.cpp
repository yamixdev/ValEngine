// The doors, the glass and the plates of the map: the key, the bullets, and what is seen and heard of them.
#include "app/app.h"
#include "app/locale.h"
#include "app/game_hud/key_icon.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cmath>

namespace {
    // Switch_BlackMarket: what comes out of the switch of a door that broke, until the next round
    constexpr const char *kDeadSwitch = "Amb_DestroyedSwitch_VFX_Burst", *kDeadSwitchStays = "Amb_DestroyedSwitch_VFX_Loop";

    using RawMatrix = float[16];
    Matrix matrixOf(const RawMatrix& m, const Vec3& by = {}) {
        Matrix r;
        std::copy(m, m + 16, r.begin());
        r[12] += by.x;
        r[13] += by.y;
        r[14] += by.z;
        return r;
    }
}

void App::resetParts() {
    portals.reset();
    mapUse.reset();
    ambience.startRound(time);
    if (!parts.count()) return;
    impacts.endOfPart(kDeadSwitchStays);
    for (PartSound& s : level.map.partSounds) sound.stop(s.event);
    partsHeard.clear();
    parts.reset();
    placeParts();
}

void App::placeParts() {
    for (int k = 0; k < int(parts.count()); k++) {
        const PartCpu& p = level.map.parts[size_t(k)];
        for (const PartCpu::Piece& i : p.pieces) {
            Scene::Change now{.by = parts.moved(k), .gone = parts.broken(k) && !i.stays, .glows = i.showsLife};
            if (i.showsLife) now.glow = parts.glow(k);
            if (p.turns) now.turn = parts.angle(k), now.pivot = p.hinge, now.axis = {0, 0, 1};
            scene.changePiece(renderer, i.index, now);
            if (i.paints) scene.paintLife(renderer, i.index, parts.life(k));
        }
        for (const PartCpu::Switch& s : p.switches) {
            if (s.lamp >= 0) scene.changePiece(renderer, s.lamp, {.glows = !s.gem || parts.wait(k) > 0, .glow = parts.lamp(k)});
            if (s.lever >= 0) scene.changePiece(renderer, s.lever, {.turn = s.leverTurn * parts.lever(k), .pivot = s.pivot, .axis = s.axis});
        }
    }
}

void App::stepParts() {
    if (!parts.count()) return;
    const float radius = settings.mov.radius;
    if (const int at = alive ? parts.atHand(camera.eye).part : -1; at >= 0 && clicked[ActUse]) parts.use(at);
    std::vector<MapParts::Body> there;
    if (alive) there.push_back({player.pos, radius, player.height, !player.onGround});
    for (const Bot& b : bots.list)
        if (b.alive) there.push_back({b.j.pos, radius, b.j.height, !b.j.onGround});
    parts.step(dt, player.pos, radius, player.height, there);
    for (const size_t who : parts.takeCrushed())
        if (!(alive && who == 0)) bots.blast(there[who].feet + Vec3{0, 0, there[who].height / 2}, 5);
        else if (life > 0) dieOfMap("Crush");  // Comp_Actor_CrushBox
    for (const MapParts::News& n : parts.takeNews()) {
        const PartCpu& p = level.map.parts[size_t(n.part)];
        const Box box = parts.box(n.part);
        const Vec3 middle = p.byItself ? Vec3{p.at[12], p.at[13], p.at[14]} : (box.min + box.max) * .5f;
        if (n.what != MapParts::Arrives) impacts.clearInside(box);
        // the bots hear what the player does to it, and not what one of them does
        constexpr float kOwn = 400;
        if (n.what != MapParts::Arrives && alive && bots.pilot && botsActive()
            && std::none_of(bots.list.begin(), bots.list.end(), [&](const Bot& b) { return b.alive && dot(b.j.pos - middle, b.j.pos - middle) < kOwn * kOwn; }))
            bots.pilot->noise(middle);
        const std::string &starts = n.opening ? p.starts : p.closes, &ends = n.opening ? p.ends : p.closed;
        if (!p.byItself) partSound(starts, n.part, true);
        partSound(n.what == MapParts::Starts ? starts : n.what == MapParts::Arrives ? ends : p.breaks, n.part, false);
        if (n.what != MapParts::Breaks) continue;
        // the glass bursts half its height above its own place
        impacts.ofPart(p.effect, matrixOf(p.at, p.touch ? Vec3{0, 0, (p.box.max.z - p.box.min.z) / 2} : parts.moved(n.part)));
        for (const PartCpu::Switch& s : p.switches) {
            impacts.ofPart(kDeadSwitch, matrixOf(s.at));
            impacts.ofPart(kDeadSwitchStays, matrixOf(s.at), true);
        }
    }
    placeParts();
}

// Where the game attaches the sound of a part. The slab of Lotus turns around the actor, which has it (PlayContinuousEffect); the one of Summit has it
// on a line as wide as the door, DoorWidthSpline, at the point nearest to who hears.
Vec3 App::partHeardAt(int part) const {
    const PartCpu& p = level.map.parts[size_t(part)];
    const Vec3 at{p.at[12], p.at[13], p.at[14]};
    if (p.turns != 0) return p.hinge;
    if (p.byItself) return at;
    if (p.crushes) {
        constexpr float kHalf = 300;
        const Vec3 along{p.at[0], p.at[1], p.at[2]};
        return at + along * std::clamp(dot(camera.eye - at, along), -kHalf, kHalf);
    }
    const Box box = parts.box(part);
    return (box.min + box.max) * .5f;
}

void App::partSound(const std::string& name, int part, bool stops) {
    for (size_t i = 0; i < level.map.partSounds.size(); i++) {
        PartSound& s = level.map.partSounds[i];
        if (s.event.name != name) continue;
        if (stops) {
            sound.stop(s.event, part);
            continue;
        }
        const Vec3 at = partHeardAt(part), d = at - camera.eye;
        sound.playFollowed(s.event, s.curves, std::sqrt(dot(d, d)), directionOf(at, camera.eye), 0, part);
        if (std::find(partsHeard.begin(), partsHeard.end(), std::pair{part, i}) == partsHeard.end()) partsHeard.push_back({part, i});
        if (test.on) surfaceSounds.played += "part " + s.event.name + " at " + std::to_string(at.x) + ' ' + std::to_string(at.y) + ' ' + std::to_string(at.z) + '\n';
    }
}

// A door takes seconds to move, and who hears it walks and turns meanwhile.
void App::followParts() {
    for (const auto& [part, i] : partsHeard) {
        const Vec3 at = partHeardAt(part), d = at - camera.eye;
        sound.follow(level.map.partSounds[i].event, level.map.partSounds[i].curves, std::sqrt(dot(d, d)), directionOf(at, camera.eye), part);
    }
}

// Each bullet once on each part, with the force it has when it gets there.
void App::hitParts(const std::vector<Bullet>& bullets, const Damage& damage) {
    for (const Bullet& b : bullets) {
        int last = -1;
        for (const Touch& t : b.path.touches)
            if (t.part >= 0 && t.part != last && t.dist <= (b.didHit ? b.hitAt : b.path.until) + 1)
                parts.damage(last = t.part, damage.at(t.dist, 0) * b.path.left(t.dist - 1));
    }
}

// The words of what is at hand (Interactable_Strings). A rope has the panel of the screen (UsablesHUDElement); a switch, one that hangs in the world next to the switch and faces the camera. The
// numbers are of InWorldUsableWidgetZOffsetCurve and InWorldUsableWidgetScalingCurve, by the distance to the player.
void App::hudUse() {
    const auto [part, which] = alive && parts.count() ? parts.atHand(camera.eye) : MapParts::Hand{};
    if (part < 0) {
        if (!ropeAtHand()) return;
        return gameHud.drawUse(useKey(), player.rope ? tr("DETACH") : tr("ATTACH"));
    }
    const int seconds = int(std::ceil(parts.wait(part)));
    const PartCpu::Switch& s = level.map.parts[size_t(part)].switches[size_t(which)];
    if (seconds && !s.counts) return;
    const float (&m)[16] = s.at;
    const Vec3 d = player.pos + Vec3{0, 0, player.height / 2} - Vec3{m[12], m[13], m[14]};
    const float away = std::sqrt(dot(d, d)) / 12000, up = -30 - 320 * away, unit = (.2f + 9.1f * away) * std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    drawUseAt({m[12] + m[8] * up, m[13] + m[9] * up, m[14] + m[10] * up}, unit,
        doorPrompt(seconds), !seconds);
}

int App::useKey() const {
    const auto& keys = settings.keys.t[ActUse];
    return keys[0] ? keys[0] : keys[1];
}

// unit: cm of each unit of the panel
void App::drawUseAt(const Vec3& center, float unit, const std::string& what, bool ready) {
    Vec3 ahead = center - viewCamera().eye;
    ahead = ahead * (1 / std::max(1.f, std::sqrt(dot(ahead, ahead))));
    const Vec3 flat{-ahead.y, ahead.x, 0}, right = flat * (1 / std::max(1e-3f, std::sqrt(dot(flat, flat)))), down = cross(right, ahead);
    float vp[16];
    cameraMatrix(viewCamera(), renderer.aspect(), vp);
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const auto place = [&](ImVec2 at) {
        const Vec3 p = center + right * (at.x * unit) + down * (at.y * unit);
        const float w = std::max(1.f, vp[12] * p.x + vp[13] * p.y + vp[14] * p.z + vp[15]);
        return ImVec2{(1 + (vp[0] * p.x + vp[1] * p.y + vp[2] * p.z + vp[3]) / w) * screen.x / 2,
            (1 - (vp[4] * p.x + vp[5] * p.y + vp[6] * p.z + vp[7]) / w) * screen.y / 2};
    };
    if (vp[12] * center.x + vp[13] * center.y + vp[14] * center.z + vp[15] < 5) return;  // behind
    gameHud.drawUse(useKey(), what, ready, place);
}
