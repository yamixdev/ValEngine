// Plays the narration: the announcer, the agent of the player and what one hears of the enemies. The files are read from the installed
// game (format in tools/extractor, Weapon.Voices); a voice that did not arrive yet stays silent.
#pragma once
#include "engine/audio/sound.h"
#include "game/modes/narration.h"
#include <filesystem>
#include <future>
#include <map>
#include <memory>

class Narrator {
public:
    static constexpr const char* kVersion = "TVO3";
    static constexpr const char* kAnnouncer = "Announcer";
    static std::filesystem::path fileOf(const std::filesystem::path& folder, const std::string& who) { return folder / (who + ".voices"); }

    explicit Narrator(std::filesystem::path folder) : folder_(std::move(folder)) {}
    void use(const std::string& agent);  // the one of the player, by the name of its file
    void expect(const std::string& agent) { load(agent + kEnemy); }  // an enemy that will be heard
    void update(double time);  // takes what finished loading; once per frame
    bool ready() const { return find(kAnnouncer) && find(agent_); }
    void say(Sound& sound, const Narration::Lines& lines);  // also once per frame: what was waiting for its turn comes with it
    // A line of the skin of the weapon or of an ability, by the same mouth and the same rules as those of the agent. The pointer keeps its sound.
    // waits: for the announcer to finish; delay and patience as in VoiceLine.
    void speak(Sound& sound, std::shared_ptr<SoundEvent> line, int priority, bool waits, float delay = 0, float patience = 0);
    void deathOf(Sound& sound, const std::string& agent, float dist, const Direction& toward);
    void silence(Sound& sound);

    std::string played;  // what was said, while a test keeps it
    bool keepsList = false;
private:
    static constexpr const char* kEnemy = ".enemy";
    struct Voice {
        std::vector<SoundEvent> lines;  // the name of each one is its moment
        std::vector<std::vector<std::vector<float>>> curves;  // of each line, by voice: volume every 250 uu
    };
    struct Mouth {
        std::shared_ptr<SoundEvent> line;
        double until = 0;
        int priority = 0;
    };
    static std::unique_ptr<Voice> read(const std::filesystem::path& file);
    void load(const std::string& who);
    Voice* find(const std::string& who) const;
    void play(Sound& sound, Mouth& mouth, std::shared_ptr<SoundEvent> line, int priority, double lag);

    std::filesystem::path folder_;
    std::string agent_;
    double time_ = 0;
    Mouth announcer_, player_;
    struct Waiting {
        std::shared_ptr<SoundEvent> line;
        int priority;
        bool waits;
        float delay;
        double until;
    };
    std::optional<Waiting> waiting_;  // of the agent
    // never released: a line may still be playing from them
    std::map<std::string, std::unique_ptr<Voice>> voices_;
    std::map<std::string, std::future<std::unique_ptr<Voice>>> loading_;
    std::map<std::string, double> missing_;  // when to look again for one still being extracted
};
