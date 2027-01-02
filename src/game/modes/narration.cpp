#include "game/modes/narration.h"
#include <utility>

namespace {
    constexpr int kTeam = 5;
    constexpr float kEffortCooldown = .6f;  // EffortCooldownSeconds
    constexpr float kBarely = 33;  // life that makes the agent say it almost died

    VoiceLine agent(std::vector<std::string> moments, int priority = 1, bool waits = false, float delay = 0) {
        return {false, std::move(moments), priority, waits, delay};
    }
    VoiceLine announcer(const char* moment) { return {true, {moment}, 3}; }
}

void Narration::reset(unsigned seed) {
    *this = {};
    rng_.seed(seed);
}

void Narration::begin() {
    kills_ = 0;
    left_ = killsAtDefuse_ = -1;
    clock_.reset();
    late_ = resumed_ = false;
}

// In the game these come when it is planted, by whoever planted it; here it is already there when the round starts.
Narration::Lines Narration::planted(bool ours) {
    begin();
    Lines r{announcer("spike-planted")};
    if (ours) r.push_back(agent({"spike-planted"}, 3, true));
    r.back().cuts = true;
    return r;
}

Narration::Lines Narration::defuse(float left) {
    const int before = std::exchange(killsAtDefuse_, kills_);
    if (int(left) <= 10) {
        if (std::exchange(late_, true)) return {};
        return {agent({"defuse-late"})};
    }
    // back to it after killing who was in the way
    if (before < 0 || kills_ <= before || std::exchange(resumed_, true)) return {};
    VoiceLine line = agent({"defuse-resume"});
    line.patience = 5;
    return {line};
}

// The round is won here, and not by the last kill: whoever was alone against two or more hears the clutch now.
Narration::Lines Narration::wonBySpike(bool defused, int left) {
    Lines r;
    if (kills_ + std::max(0, left) >= 2) r.push_back(announcer("clutch"));
    // the agent only says it with nobody left to fight, as in the game
    if (defused && left == 0) r.push_back(agent({"defused"}, 3, true));
    return r;
}

// The line about how the match is going comes once each time that changes; the others are the common ones.
Narration::Lines Narration::start(bool defense, int ahead) {
    begin();
    const int far = std::abs(ahead);
    const bool known = far == 0 || (far >= 3 && far <= 5) || far >= 10;  // MatchWinningLosingTied
    const std::string state = std::string(defense ? "start-defense" : "start-attack") + (ahead > 0 ? "-winning" : ahead < 0 ? "-losing" : "");
    const bool common = !known || state == lastStart_;
    if (!common) lastStart_ = state;
    VoiceLine line = common ? agent({"start", state}) : agent({state, "start"});
    line.cuts = true;
    return {line};
}

Narration::Lines Narration::kill(const KillFacts& k) {
    kills_++;
    Lines r;
    const auto speaks = [&](VoiceLine l) { if (!k.skinSpeaks) r.push_back(std::move(l)); };
    const int turn = k.streak > 0 ? k.streak : k.left < 0 ? (kills_ - 1) % kTeam + 1 : kills_;
    if (k.left == 0 && !k.wins) {
        const char* times = turn == 3 ? "triple" : turn == 4 ? "quadra" : turn == kTeam ? "ace" : k.knife ? "knife" : "kill";
        speaks(agent({times, "kill"}));
    } else if (turn == kTeam) {
        // the announcer only calls an ace after a round of five, which no mode here has
        if (k.left == 0) r.push_back(announcer("clutch"));
        speaks(agent({"ace", "kill"}, 3, true));
    } else if (k.left == 0 && kills_ >= 2) {  // alone against two or more
        r.push_back(announcer("clutch"));
        speaks(agent({"clutch", "last"}, 3, true));
    } else if (k.left == 0) {
        if (k.knife) speaks(agent({"last-knife", "last"}, 3, true));
        else if (k.life <= kBarely) speaks(agent({"barely", "last"}, 3, true));
        else if (rng_() % 2) speaks(agent({"last " + k.victim, "last"}, 3, true));
        else speaks(agent({"last"}, 3, true));
    } else if (turn == 3) speaks(agent({"triple", "kill"}));
    else if (turn == 4) speaks(agent({"quadra", "kill"}));
    else if (k.knife) speaks(agent({"knife", "kill"}));
    else {
        // InRoundKill_RandomWeight: the victim, a group of agents (which has no lines here) or the headshot
        const unsigned about = rng_() % 3;
        if (about == 0) speaks(agent({"kill " + k.victim, "kill"}));
        else if (about == 2 && k.head) speaks(agent({"headshot", "kill"}));
        else speaks(agent({"kill"}));
    }
    return r;
}

Narration::Lines Narration::step(float dt, int left, std::optional<float> clock) {
    Lines r;
    sinceEffort_ += dt;
    if (left == 1 && left_ > 1) r.push_back(announcer("last-enemy"));
    left_ = left;
    const auto crossed = [&](float mark) { return clock && clock_ && *clock <= mark && *clock_ > mark; };
    if (left != 0) {
        if (crossed(30)) r.push_back(announcer("30-seconds"));
        if (crossed(10)) r.push_back(announcer("10-seconds"));
    }
    clock_ = clock;
    return r;
}

Narration::Lines Narration::hurt(float damage) {
    if (sinceEffort_ < kEffortCooldown) return {};
    sinceEffort_ = 0;
    const int whole = int(damage);
    VoiceLine line = whole >= 75 ? agent({"pain-high"}, 0) : whole >= 20 ? agent({"pain-medium"}, 0) : agent({"pain-light"}, 0, false, .25f);
    line.cuts = true;  // always heard, and any other line may come over it
    return {line};
}

Narration::Lines Narration::died() {
    kills_ = 0;
    return {agent({"death"}, 6)};
}
