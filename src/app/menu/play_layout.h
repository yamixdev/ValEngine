#pragma once
#include "game/drills/drill_plan.h"
#include <algorithm>
#include <vector>

// The play page is laid out in 1080-high HUD units, not screen pixels.
namespace play_menu {
    constexpr float kTop = 172, kBottom = 952, kGap = 24;
    constexpr float kMapTop = kTop + 40, kLaunchY = 874;
    struct Layout {
        float side, maps, stageX, stageWidth, launchWidth;
        int mapColumns;
        float mapCardWidth;
    };
    inline Layout layout(float width) {
        const float side = std::clamp(width * .04f, 20.f, 76.f);
        const float maps = std::clamp(width * .2f, 170.f, 340.f);
        const int columns = maps >= 310 ? 2 : 1;
        const float stageX = side + maps + kGap;
        const float stageWidth = width - stageX - side;
        return {side, maps, stageX, stageWidth, std::min(250.f, stageWidth * .4f), columns, (maps - 10 * (columns - 1)) / columns};
    }

    // A selected drill may disappear or become unplayable when the on-disk list refreshes.
    inline const SavedDrill* selected(const std::vector<const SavedDrill*>& drills, const std::filesystem::path& file) {
        if (file.empty()) return nullptr;
        for (const SavedDrill* d : drills)
            if (d->file == file && d->spots > 0) return d;
        return nullptr;
    }
}
