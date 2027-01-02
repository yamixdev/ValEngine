// Sounds that depend on a surface: the steps, jumps and landings of each agent, the bullets and the knives on walls. Read from the installed
// game (format in tools/extractor, Weapon.Surfaces).
#pragma once
#include "engine/audio/sound.h"
#include "game/player/footsteps.h"
#include "game/weapons/penetration.h"
#include <filesystem>
#include <future>
#include <map>

class SurfaceSounds {
public:
    static bool isCurrent(const std::filesystem::path& folder);
    bool init(const std::filesystem::path& folder);
    void use(const std::string& agent);  // by the name of its file
    void expect(const std::string& agent);  // an enemy that will be heard: loads its steps
    void expectKnife(const std::string& event) { load(event); }
    void update();  // takes what finished loading; once per frame
    void step(Sound& sound, Foot foot, int surface, const std::string& weapon);
    // The step of an enemy, which the game records apart. detour: cm that the way around the walls is
    // longer than the straight line, 0 for one in sight.
    void stepOf(Sound& sound, const std::string& agent, Foot foot, int surface, float dist, const Direction& toward, float detour);
    Muffle shotMuffle(float detour) const { return muffle("shot", 0, detour); }  // of the weapon of an enemy
    void knife(Sound& sound, const std::string& event, int surface, float dist);  // event: the one of the knife in hand
    void impact(Sound& sound, Touch::Kind kind, int surface, float dist, const Direction& toward);
    float pace = .3f, landing = 105;
    std::string played;  // what was asked to play, while a test keeps it
    bool keepsList = false;
private:
    // One event of the game, with one sound for each surface or the same for all.
    struct Event {
        std::vector<int> which;
        std::vector<SoundEvent> sounds;
        std::vector<std::vector<std::vector<float>>> curves;  // of each sound, by voice: volume every 250 uu
    };
    struct Line { std::string kind, who, moment, event; };
    // How a sound changes with the distance (low pass, 0 to 100, every 250 uu) and behind walls (every half unit of what path_ gives).
    struct Rule {
        std::vector<float> dull, low, high, gain;
    };
    Muffle muffle(const std::string& event, float dist, float detour) const;
    static std::unique_ptr<Event> read(const std::filesystem::path& file);
    void load(const std::string& event);
    void play(Sound& sound, const Line& line, int surface, float dist = -1, const Direction& toward = {}, const Muffle& muffle = {});
    std::filesystem::path folder_;
    std::vector<Line> lines_;
    std::vector<float> path_;  // how much a wall muffles, for each 75 cm of detour
    std::vector<Rule> rules_;
    std::map<std::string, size_t> ruleOf_;
    std::string agent_;
    // never released: a voice may still be playing from them
    std::map<std::string, std::unique_ptr<Event>> events_;
    std::map<std::string, std::future<std::unique_ptr<Event>>> loading_;
};
