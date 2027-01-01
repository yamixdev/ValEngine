// What the screen says to whoever can defuse the spike (DefusedtUsableHUDComponent). Where it stands on the screen is ours.
#include "app/game_hud/game_hud.h"
#include "app/locale.h"
#include "app/game_hud/key_icon.h"
#include <algorithm>

void GameHud::drawDefuse(int key, float progress) {
    constexpr HudColor kWhite{};
    constexpr float kTop = 664, kPoints = 12, kSide = 10, kHeight = 48, kIcon = 64, kGap = 8;
    const float center = art.width() / 2, middle = kTop + kHeight / 2;
    const auto wide = [&](const char* text) { return art.measure(HudArt::Medium, kPoints, text).x; };
    const auto panel = [&](float width) {
        const ImVec2 at{center - width / 2, kTop};
        art.blur(at, {width, kHeight}, 8);
        art.rect(at, {width, kHeight}, kWhite.faded(.2f));
        for (const float y : {kTop, kTop + kHeight - 1}) {
            art.rect({at.x, y}, {width, 1}, kWhite.faded(.5f));
            for (const float x : {at.x, at.x + width - 6}) art.rect({x, y}, {6, 1}, kWhite);
        }
        return at.x;
    };
    if (progress < 0) {
        const float hold = wide(loc::tr("HOLD")) + 2 * kSide, use = wide(loc::tr("TO DEFUSE")) + 2 * kSide, icon = keyIcon::width(art, key);
        const float x = panel(hold + icon + use);
        art.centered(HudArt::Medium, kPoints, {x + hold / 2, middle}, loc::tr("HOLD"), kWhite);
        keyIcon::draw(art, key, {x + hold, middle - keyIcon::kHeight / 2});
        art.centered(HudArt::Medium, kPoints, {x + hold + icon + use / 2, middle}, loc::tr("TO DEFUSE"), kWhite);
        art.image(art.find("spike"), {center - kIcon / 2, kTop + kHeight + kGap}, {kIcon, kIcon}, kWhite, false, true);
        return;
    }
    panel(wide(loc::tr("DEFUSING")) + 2 * kSide);
    art.centered(HudArt::Medium, kPoints, {center, middle}, loc::tr("DEFUSING"), kWhite);
    constexpr ImVec2 kBar{256, 20}, kTick{2, 20};
    constexpr float kFrame = 6;
    const ImVec2 at{center - kBar.x / 2, kTop + kHeight + kGap + kFrame};
    art.blur({at.x, at.y - kFrame}, {kBar.x, kBar.y + 2 * kFrame}, 8);
    art.rect({at.x, at.y - kFrame}, {kBar.x, kBar.y + 2 * kFrame}, kWhite.faded(.2471f));
    art.rect(at, kBar, {0, 0, 0, .55f});
    art.rect(at, {kBar.x * std::clamp(progress, 0.f, 1.f), kBar.y}, {.8308f, .855f, .4452f});
    // the half that is kept
    art.rect({center - kTick.x / 2, at.y}, kTick, kWhite.faded(.75f));
}
