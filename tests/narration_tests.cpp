#include "game/modes/narration.h"
#include <cstdio>
#include <set>

static int failures = 0;
static void verifies(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", name);
    failures += !ok;
}

static std::string first(const Narration::Lines& l, bool announcer) {
    for (const VoiceLine& v : l)
        if (v.announcer == announcer) return v.moments.front();
    return "";
}

static KillFacts left(int n) {
    KillFacts k;
    k.victim = "Wushu";
    k.left = n;
    return k;
}

int main() {
    Narration n;
    n.reset(1);
    verifies("a new match starts tied", first(n.start(false, 0), false) == "start-attack");
    verifies("the second start is a common one", first(n.start(false, 0), false) == "start");
    verifies("the start cuts what was left of the round before", n.start(false, 0).front().cuts);
    verifies("three rounds ahead", first(n.start(false, 3), false) == "start-attack-winning");
    verifies("one round ahead has no line of its own", first(n.start(false, 1), false) == "start");
    verifies("defense, losing", first(n.start(true, -4), false) == "start-defense-losing");

    n.start(false, 0);
    n.step(.01f, 5, 60.f);
    n.kill(left(4));
    n.kill(left(3));
    verifies("third kill", first(n.kill(left(2)), false) == "triple");
    verifies("two left: nothing from the announcer", n.step(.01f, 2, 50.f).empty());
    verifies("fourth kill", first(n.kill(left(1)), false) == "quadra");
    verifies("one enemy remaining", first(n.step(.01f, 1, 40.f), true) == "last-enemy");
    verifies("said only once", n.step(.01f, 1, 39.f).empty());
    verifies("thirty seconds", first(n.step(.01f, 1, 29.9f), true) == "30-seconds");
    verifies("ten seconds", first(n.step(.01f, 1, 9.9f), true) == "10-seconds");
    const auto ace = n.kill(left(0));
    verifies("the announcer never says ace", first(ace, true) == "clutch");
    verifies("ace of the agent waits for it", first(ace, false) == "ace" && ace.back().waits);

    n.start(false, 0);
    n.step(.01f, 1, {});
    verifies("a round of one enemy has no last enemy", n.step(.01f, 1, {}).empty());
    KillFacts weak = left(0);
    weak.life = 20;
    verifies("almost died", first(n.kill(weak), false) == "barely");

    n.start(false, 0);
    n.kill(left(1));
    verifies("alone against two is a clutch", first(n.kill(left(0)), true) == "clutch");

    n.start(false, 0);
    for (int i = 0; i < 4; i++) n.kill(left(-1));
    const auto fifth = n.kill(left(-1));
    verifies("without rounds, the fifth is an ace of the agent", first(fifth, false) == "ace" && first(fifth, true).empty());
    verifies("and the count goes on", first(n.kill(left(-1)), true).empty());
    const auto timed = [&](int streak) {
        KillFacts k = left(-1);
        k.streak = streak;
        return first(n.kill(k), false);
    };
    n.start(false, 0);
    for (int i = 0; i < 4; i++) timed(1);
    verifies("the fifth kill of a life is no ace with the streak lost", timed(1) != "ace");
    for (int i = 2; i < 5; i++) timed(i);
    verifies("   it is with five in a row", timed(5) == "ace");
    verifies("   and not at the tenth", timed(8) != "triple" && timed(10) != "ace");
    std::set<std::string> about;
    for (int i = 0; i < 60; i++) {
        n.start(false, 0);
        KillFacts k = left(-1);
        k.head = true;
        about.insert(first(n.kill(k), false));
    }
    verifies("common kills vary", about == std::set<std::string>{"kill", "kill Wushu", "headshot"});
    int above = 0;
    n.start(false, 0);
    for (int i = 0; i < 4; i++) above += n.kill(left(-1)).back().priority > 1;
    verifies("no kill before the fifth stops another one's line", above == 0 && !interrupts(1, 1));
    verifies("the fifth does", interrupts(n.kill(left(-1)).back().priority, 1));
    verifies("pain gives way to a kill, and a kill does not to pain", interrupts(1, 0) && !interrupts(0, 1) && !interrupts(0, 0));
    verifies("an ace gives way to another as high", interrupts(3, 3) && !interrupts(2, 3) && !interrupts(2, 2) && interrupts(3, 2));

    const auto planted = n.planted(true);
    verifies("the spike planted by the player", first(planted, true) == "spike-planted" && first(planted, false) == "spike-planted" && planted.back().waits);
    verifies("   and by the others", first(n.planted(false), false).empty());
    verifies("nothing to say the first time it is defused", n.defuse(40).empty());
    verifies("   nor the second, with nobody killed", n.defuse(39).empty());
    n.kill(left(2));
    verifies("back to it after a kill", first(n.defuse(30), false) == "defuse-resume");
    n.kill(left(1));
    verifies("   only once", n.defuse(25).empty());
    verifies("too late", first(n.defuse(10.5f), false) == "defuse-late");
    verifies("   only once", n.defuse(9).empty());
    KillFacts open = left(0);
    open.wins = false;
    verifies("the last one is no clutch with the spike still to defuse", first(n.kill(open), true).empty() && first(n.wonBySpike(true, 1), false).empty());
    verifies("   defusing it is", first(n.wonBySpike(true, 0), true) == "clutch");
    verifies("defused", first(n.wonBySpike(true, 0), false) == "defused");
    n.planted(false);
    verifies("another round says it all again", first(n.defuse(5), false) == "defuse-late");

    KillFacts skin = left(-1);
    skin.skinSpeaks = true;
    verifies("a skin with a voice speaks instead of the agent", n.kill(skin).empty());

    n.start(false, 0);
    n.step(1, -1, {});
    verifies("pain by the damage", first(n.hurt(80), false) == "pain-high");
    verifies("not two at once", n.hurt(30).empty());
    n.step(1, -1, {});
    const auto pain = n.hurt(30);
    verifies("medium pain", first(pain, false) == "pain-medium");
    verifies("pain is heard over any other line", pain.front().cuts);
    n.kill(left(-1));
    verifies("death ends the count", first(n.died(), false) == "death" && n.kills() == 0);
    std::printf("%d failures\n", failures);
    return failures != 0;
}
