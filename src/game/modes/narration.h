// When the announcer and the agents speak, by the rules of the voice components of the game. Only decides: the lines are played by
// Narrator. A mode with rounds tells how many enemies are left; in one without end, each five kills count as a team.
#pragma once
#include <algorithm>
#include <optional>
#include <random>
#include <string>
#include <vector>

struct VoiceLine {
    bool announcer = false;
    std::vector<std::string> moments;  // in order: the first one this voice has
    // While it speaks, a voice at 0 or 1 only stops for a line of 2 or more; at 2, for one of 3 or more; from 3 on, for another as high.
    // What cannot stop it is not said: that is why several kills in a row have a single line. See interrupts().
    int priority = 1;
    bool waits = false;  // for the announcer to finish
    float delay = 0;  // seconds
    bool cuts = false;  // whatever this voice was still saying about the round before
    float patience = 0;  // seconds it may wait for the voice to finish, when it cannot stop it
};

// BaseVOComponent. Pain, which is 0, gives way to anything else: ours.
constexpr bool interrupts(int priority, int speaking) {
    return speaking <= 0 ? priority > 0 : speaking >= 3 ? priority >= speaking : priority > std::max(speaking, 1);
}

struct KillFacts {
    std::string victim;  // file of its agent
    bool head = false, knife = false;
    bool skinSpeaks = false;  // the weapon has a voice of its own, which replaces the one of the agent
    float life = 100;  // of the player
    int left = -1;  // enemies of the round; negative: no rounds
    int streak = 0;  // kills in a row, when the mode counts them by time; 0: the ones of this life count
    bool wins = true;  // with nobody left the round is won; not with a spike still to defuse
};

class Narration {
public:
    using Lines = std::vector<VoiceLine>;
    void reset(unsigned seed);  // another match
    Lines start(bool defense, int ahead);  // the round begins; ahead: rounds won minus rounds lost
    Lines planted(bool ours);  // the round begins with the spike on the ground, instead of start
    Lines defuse(float left);  // the player begins to defuse it; left: seconds until it explodes
    Lines wonBySpike(bool defused, int left);  // the player defused it, or theirs exploded; left: enemies still alive
    Lines kill(const KillFacts& k);
    // Once per frame while the round runs. clock: seconds left, when time ends the round: with the spike planted, it does not.
    Lines step(float dt, int left, std::optional<float> clock);
    Lines hurt(float damage);  // the player, and stays alive
    Lines died();
    int kills() const { return kills_; }  // of this life
private:
    void begin();
    int kills_ = 0, left_ = -1;
    int killsAtDefuse_ = -1;  // of the last time it was begun
    bool late_ = false, resumed_ = false;  // already said in this round
    std::optional<float> clock_;
    float sinceEffort_ = 9;
    std::string lastStart_;
    std::mt19937 rng_{1};
};
