#pragma once
#include "game/drills/drill_plan.h"
#include <algorithm>
#include <optional>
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

    struct DrillActions {
        float details, share, start;
    };
    inline DrillActions drillActions(float width, float shareTextWidth, float startTextWidth) {
        const float share = std::min(width * .32f, std::max(108.f, shareTextWidth + 26));
        const float start = std::min(width * .28f, std::max(120.f, startTextWidth + 40));
        return {width - share - start, share, start};
    }

    inline bool canStart(const SavedDrill& d) { return d.spots > 0 && !d.file.empty(); }
    inline bool canLaunch(const DrillPlan& d, const std::string& map, std::optional<bool> defense) {
        return !d.spots.empty() && d.map == map && (!defense || d.defense == *defense);
    }

    inline bool loadSelection(DrillPlan& plan, const SavedDrill& row, const std::string& map) {
        return canStart(row) && loadPlan(plan, row.file) && canLaunch(plan, map, row.defense)
            && plan.title == row.name && plan.site == row.site && plan.spots.size() == row.spots;
    }

    // A selected drill may disappear or become unplayable when the on-disk list refreshes.
    inline const SavedDrill* selected(const std::vector<const SavedDrill*>& drills, const std::filesystem::path& file) {
        if (file.empty()) return nullptr;
        for (const SavedDrill* d : drills)
            if (d->file == file && canStart(*d)) return d;
        return nullptr;
    }
}
