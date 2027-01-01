// The room of the Collection and the skin being looked at in it. One that was already read is shown as its model, which can be turned
// with the mouse and goes back to its pose as if a magnet held it; until then, there is its picture.
#include "app/app.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr float kFov = 28, kSway = .34f, kLift = .1f;  // how far it turns by itself, in radians
    constexpr float kMostTurn = 3.7f, kMostLift = 1.5f;  // where the pull of the mouse would end, in radians

    // The further it is, the harder it is to pull.
    float reached(float pull, float most) { return most * pull / (most + std::abs(pull)); }
    float pullFor(float at, float most) { return at / (1 - std::min(std::abs(at) / most, .95f)); }

    void spring(float& at, float& speed, float target, float rate, float damping, float dt) {
        speed += (rate * rate * (target - at) - 2 * damping * rate * speed) * dt;
        at += speed * dt;
    }
}

// Follows the hand with some weight; let go, it is pulled back, passes its pose a little and stops there.
void App::swingShowcase() {
    Showcase& s = showcase;
    const ImVec2 target = s.held ? ImVec2{reached(s.pull.x, kMostTurn), reached(s.pull.y, kMostLift)} : ImVec2{0, 0};
    const float rate = s.held ? 20.f : 8.5f, damping = s.held ? 1.f : .5f;
    constexpr float kSlice = 1 / 240.f;
    for (float left = std::min(dt, .1f); left > 0; left -= kSlice) {
        const float step = std::min(left, kSlice);
        spring(s.turned.x, s.speed.x, target.x, rate, damping, step);
        spring(s.turned.y, s.speed.y, target.y, rate, damping, step);
    }
    const float goes = s.held ? 1.f : 0.f;
    s.open += (goes - s.open) * (1 - std::exp(-(s.held ? 11.f : 6.f) * dt));
    if (std::abs(goes - s.open) < .002f) s.open = goes;
}

// at, size: the room it has, in the units of the menu.
void App::showSkin(const std::string& name, const std::string& color, ImVec2 at, ImVec2 size) {
    Showcase& s = showcase;
    const std::string key = name + '|' + color;
    if (s.key != key || time - s.checked > .5) {
        s.checked = time;
        const Skin* skin = color.empty() ? nullptr : findSkin(name, color);
        const bool isRead = isCurrent(weaponFile(name)) && (!skin || isCurrent(skinFile(dataFolder, *skin), "TRAt"));
        if (s.key != key) {
            s.key = key;
            s.asked = s.ready = false;
            s.turned = s.speed = {0, 0};
            s.zoom = s.zoomWanted = 1;
            s.since = time;
        }
        if (isRead && !s.asked) {
            if (!s.opened) s.opened = s.weapon.init(renderer, s.error);
            s.weapon.silent = true;
            s.weapon.keeps = 3;
            if (s.opened) s.weapon.ask(renderer, name, weaponFile(name).wstring(), skin ? skinFile(dataFolder, *skin).wstring() : L"");
            s.asked = true;
        }
    }
    if (s.asked && !s.ready && s.opened && s.weapon.receive(sound, s.error) == 1) {
        s.ready = true;
        s.since = time;
    }

    bool over = false;
    const bool wasHeld = std::exchange(s.held, false);
    if (s.ready) {
        kit.zone("showcase", at, size, &over, HudArt::Silent, HudArt::Silent);
        if (over) s.zoomWanted = std::clamp(s.zoomWanted * std::pow(1.15f, ImGui::GetIO().MouseWheel), .6f, 3.5f);
        s.zoom += (s.zoomWanted - s.zoom) * (1 - std::exp(-14 * dt));
        if (ImGui::IsItemActivated()) s.pull = {pullFor(s.turned.x, kMostTurn), pullFor(s.turned.y, kMostLift)};
        s.held = ImGui::IsItemActive();
        if (s.held) {
            const ImVec2 moved = ImGui::GetIO().MouseDelta;
            s.pull.x -= moved.x / kit.art.unit() * .0085f;
            s.pull.y += moved.y / kit.art.unit() * .0065f;
        }
        if (over || s.held) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    }
    if (s.held != wasHeld) say(HudArt::SkinTurned);  // when it is taken and when it is let go, as in the game
    swingShowcase();
    kit.fade(1 - s.open);
    const float aside = (at.x + size.x / 2 - kit.center()) * (1 - s.open);  // the room and the skin go together
    s.room.aside = aside;
    s.room.panels = 1 - s.open;
    s.behindWanted = color;
    s.onStage = true;
    const float age = float(time - s.since), arrives = s.ready ? std::clamp(age / .25f, 0.f, 1.f) : 0, eased = 1 - (1 - arrives) * (1 - arrives) * (1 - arrives);
    if (s.ready) {
        const float sway = std::sin(age * .7f) * kSway;  // it never stands still, not even in the hand of the mouse
        const float whole = (name == kKnife ? .74f : .95f) * (.92f + .08f * eased) * s.zoom;
        s.view = {aside / kit.center(), 1 - (at.y + size.y / 2) / 540, size.x / kit.width() * whole, size.y / 1080 * whole,
            s.turned.x + sway, s.turned.y + kLift};
    }
    // The pictures of the game are small: shown at their own size, they stay sharp.
    if (arrives >= 1) return;
    const HudImage* picture = pictures.of(name, color);
    if (!picture) picture = kit.art.find("gun:" + name);
    if (!picture || picture->w <= 0) return;
    const float k = std::min({1.f / kit.art.unit() * 1.1f, size.x / picture->w, size.y / picture->h}), w = picture->w * k, h = picture->h * k;
    kit.art.image(picture, {at.x + (size.x - w) / 2, at.y + (size.y - h) / 2}, {w, h}, MenuKit::cream(1 - arrives));
}

// Over the world and under the menu: the skin has to be in front of the room.
void App::renderShowcase(float exposure) {
    Showcase& s = showcase;
    if (!ui.menuOpen) {
        s.room.cover = s.panels = s.platform = 0;
        // out of sight for a while, it gives its memory back
        if (!s.key.empty() && time - s.checked > 5) {
            s.weapon.forget();
            s.key.clear();
            s.asked = s.ready = false;
        }
        return;
    }
    // the picture behind leaves before the next one comes
    const HudImage* now = s.behind.empty() ? nullptr : pictures.wallpaper(s.behind);
    const HudImage* next = s.behindWanted.empty() ? nullptr : pictures.wallpaper(s.behindWanted);
    const auto viewOf = [](const HudImage* i) { return i ? i->view.Get() : nullptr; };
    if (s.behind != s.behindWanted && (viewOf(now) == viewOf(next) || !now || (s.room.seen -= dt / .12f) <= 0)) {
        s.room.seen = 0; // the next image may still be decoding
        s.behind = s.behindWanted;
        now = next;
    } else if (s.behind == s.behindWanted) s.room.seen = now ? std::min(s.room.seen + dt / .35f, 1.f) : 0;
    s.room.picture = viewOf(now);
    if (now && s.room.platform > 0) s.room.platform = 1 - s.room.seen;  // the picture has its own
    s.room.time = float(time);
    s.room.cover = level.isMenu ? 1 : s.room.cover + (s.coverWanted - s.room.cover) * (1 - std::exp(-18 * dt));
    Renderer::Room room = s.room;
    const float goes = 1 - std::exp(-22 * dt);
    room.panels = s.panels += (s.room.panels - s.panels) * goes;
    room.platform = s.platform += (s.room.platform - s.platform) * goes;
    renderer.room(room, exposure);
    const bool onStage = std::exchange(s.onStage, false);
    if (!s.ready || !onStage) return;
    Camera cam;
    cam.fovH = kFov;
    const Vec3 sun{-.55f, .3f, .78f};
    s.weapon.display(renderer, cam, Light{}, Vec3{1, 1, 1} * AirLight::kOpenAir, sun, s.view, dt);
}
