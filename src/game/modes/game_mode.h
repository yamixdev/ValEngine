// Rules of the match: when there are bots, how they behave and what a kill is worth. To create a mode, derive from GameMode and
// return it in makeGameMode.
#pragma once
#include "game/bots/bots.h"
#include "game/settings/settings.h"
#include <memory>

struct Level;

inline constexpr float kFullLife = 150;  // life and armor added

// Resolves player HP after a kill given the mode's default (modeHeals) and Settings::healOnKill (0: by mode, 1: on, 2: off).
inline float applyHealOnKill(float life, bool modeHeals, float setting) {
    if (setting >= 1.5f) return life;
    if (setting >= .5f) return kFullLife;
    return modeHeals ? kFullLife : life;
}

class GameMode {
public:
    virtual ~GameMode() = default;
    virtual bool hasBots(const Settings& settings) const = 0;
    virtual BotRules botRules(const Settings& settings, bool playerAlive) const = 0;
    virtual float lifeAfterKill(float life, const Settings& settings) const { return applyHealOnKill(life, true, settings.healOnKill); }  // like the deathmatch kit
    virtual bool endlessMagazine(const Settings&) const { return false; }
    virtual bool endlessReserve(const Settings&) const { return false; }
    virtual double respawnDelay() const { return 1.2; }  // seconds
};

std::unique_ptr<GameMode> makeGameMode(const Level& level);
