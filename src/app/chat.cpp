// What goes into the chat: what is being read from the game, how each match went, and what failed. Each thing is told once, when it
// changes, whatever the mode; whoever adds something to say calls chat.say from anywhere.
#include "app/app.h"
#include "app/locale.h"
#include "game/ui/language.h"
#include "app/locale_diagnostic.h"
#include "game/modes/ranks.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace {
    using Channel = ChatLog::Channel;
    constexpr double kLongFrame = .05;  // seconds: a stop one feels
    constexpr double kBetweenStops = 10;  // seconds between two lines about it
    constexpr double kTickAgain = 10, kTickFirst = 3;  // seconds, as in ThreadedChatMessageDisplayBoxV2

    template <class... A> std::string line(const char* how, A... a) {
        char b[512];
        std::snprintf(b, sizeof b, loc::tr(how), a...);
        return b;
    }

    std::string minutes(double seconds) { return line("%d:%02d", int(seconds) / 60, int(seconds) % 60); }

    int percent(int part, int all) { return all ? 100 * part / all : 0; }
}

void App::startChat() {
    chat.keepIn(test.on ? test.folder / L"chat.txt" : dataFolder / L"chat.log");
    chat.say(Channel::System, "ValEngine " + options.version + loc::tr(" on ") + levelTitle(), time);
}

void App::chatDrill() {
    static constexpr const char* kAmmo[]{"endless magazine", "endless ammo, with reloading", "ammo as in a match"};
    chat.say(Channel::Match, drillTitle + ", " + loc::botDifficulty(kRanks[size_t(settings.botsRank)].name)
        + loc::tr(kAmmo[std::clamp(int(settings.drillAmmo), 0, 2)]), time);
}

// The numbers since the round, or the match, began.
std::string App::chatNumbers(double seconds) const {
    const Scoreboard &s = scoreboard, &b = chatFrom.board;
    const int kills = s.kills - b.kills, hits = s.hits - b.hits;
    if (!inRussian())
        return line("%d %s, %d%% accuracy, %d%% HS, ", kills, kills == 1 ? tr("kill") : tr("kills"),
            percent(hits, s.shots - b.shots), percent(s.head - b.head, hits)) + minutes(seconds);
    return loc::count(kills, "kill", "kills", "убийство", "убийства", "убийств") + line(loc::tr(", %d%% accuracy, %d%% HS, "), percent(hits, s.shots - b.shots), percent(s.head - b.head, hits))
        + minutes(seconds);
}

// Before the numbers go back to zero, and when the game closes.
void App::chatMatch() {
    chatFrom = {};
    if (rhythm || (scoreboard.shots == 0 && scoreboard.kills == 0)) return;
    chat.say(Channel::Match, loc::tr("Match over: ") + chatNumbers(matchTime) + (deaths ? ", " + loc::count(deaths, "death", "deaths", "смерть", "смерти", "смертей") : ""), time);
}

void App::chatDeath(const BotShot& b) {
    static constexpr const char* kWhere[]{"head", "body", "legs"};
    const GameHud::Fighter f = fighter(b.agent);
    const std::string name = f.face.empty() && f.name == "Bot" ? loc::tr("Bot") : f.name;
    chat.say(Channel::Match, loc::tr("Killed by ") + name + loc::tr(" with the ") + tr(gunName(b.gun))
        + line(loc::tr(": %d to the %s, %dm"), int(std::lround(b.damage)), loc::tr(kWhere[b.region == Head ? 0 : b.region == Leg ? 2 : 1]), int(std::lround(b.dist / 100))), time);
}

void App::updateChat() {
    chatReaders();
    chatErrors();
    chatRounds();
    if (std::exchange(chatUpdate, updateReady()) != chatUpdate && chatUpdate)
        chat.say(Channel::System, loc::tr("A new version is ready: Esc, then Update and restart"), time);
    if (hasSound && gameHud.art.ready() && chat.last() != chatHeard) {
        if ((chatOpen || chatPopups()) && elapsed() > kTickFirst && time - chatTick > kTickAgain) {
            sound.play(gameHud.art.sounds[HudArt::ChatTick], 0, false, 1, AudioBus::Ui);
            chatTick = time;
        }
        chatHeard = chat.last();
    }
}

// One line for each reading, from its start to how it ended.
void App::chatReaders() {
    const auto follow = [&](const char* what, bool reading, const GameReader& r, const std::string& name) {
        ChatJob& j = chatJobs[what];
        if (reading && !j.line) {
            j = {chat.say(Channel::System, loc::tr("Reading ") + (what == std::string_view("skin") ? name : loc::tr(name)) + loc::tr(" from your VALORANT"), time, true), time, name};
        } else if (reading && time - j.told > .5) {
            j.told = time;
            for (size_t k = r.log().size(); k--;)
                if (const std::string l = screenLogLine(r.log()[k]); !l.empty()) {
                    const size_t from = l.find("] ") + 2;
                    chat.change(j.line, Channel::System, loc::tr("Reading ") + (what == std::string_view("skin") ? j.name : loc::tr(j.name)) + ": " + l.substr(from, l.find(": ", from) - from), time, true);
                    break;
                }
        } else if (!reading && j.line) {
            const bool good = r.result() == 1;
            chat.change(j.line, good ? Channel::System : Channel::Error, good ? loc::tr("Ready: ") + (what == std::string_view("skin") ? j.name : loc::tr(j.name)) + loc::tr(", in ") + minutes(time - j.since)
                : loc::tr("Could not read ") + (what == std::string_view("skin") ? j.name : loc::tr(j.name)) + ": " + (r.failure().empty() ? loc::tr("it stopped") : loc::diagnostic(r.failure())), time, false);
            if (!good && &r == &reader) chatSkinFailed = time;
            j = {};
        }
    };
    follow("hud", readingHud, hudReader, "the interface");
    follow("knife", readingKnife, knifeReader, "the knife");
    follow("hands", readingHands, handsReader, "the hands");
    follow("agents", readingAgents, agentsReader, "the agents");
    follow("impacts", readingImpacts, impactsReader, "the bullet marks");
    follow("surfaces", readingSurfaces, surfacesReader, "the steps");
    follow("voices", readingVoices, voicesReader, "the voices");
    follow("banners", readingBanners, bannerReader, "the kill banners");
    follow("stats", readingStats, statsReader, "the weapon numbers");
    follow("sky", readingSky, skyReader, "the sky");
    follow("spike", readingSpike, spikeReader, "the spike");
    follow("abilities", readingAbilities, abilitiesReader, "the abilities");
    follow("skin", request.reading, reader, request.skinName.empty() ? (inRussian() ? "" : tr("the ")) + tr(request.weapon)
        : request.skinName + " (" + tr(request.weapon) + ")");

    // Keep the original map title for identity, even when the language changes mid-read.
    ChatJob& added = chatJobs["map"];
    const std::string adding = mapReads.now().empty() ? "" : mapTitle(mapReads.now());
    if (added.line && added.name != adding) {
        std::string why;
        for (const auto& [map, title] : gameMaps())
            if (title == added.name) why = mapReads.failure(map);
        chat.change(added.line, why.empty() ? Channel::System : Channel::Error,
            why.empty() ? tr("Ready: ") + tr(added.name) + tr(", in ") + minutes(time - added.since)
                        : tr("Could not read ") + tr(added.name) + ": " + loc::diagnostic(why), time, false);
        added = {};
    }
    if (!adding.empty() && !added.line)
        added = {chat.say(Channel::System, tr("Reading ") + tr(adding) + tr(" from your VALORANT"), time, true), time, adding};

    // what an update changed
    ChatJob& again = chatJobs["refresh"];
    if (const std::string news = refresher.news(); !news.empty()) {
        if (!again.line) again = {chat.say(Channel::System, loc::tr("Updating what comes from your VALORANT: ") + news, time, true), time, "", time};
        else if (time - again.told > .5) {
            again.told = time;
            chat.change(again.line, Channel::System, loc::tr("Updating what comes from your VALORANT: ") + news, time, true);
        }
    } else if (again.line) {
        const int failed = refresher.failures() - std::exchange(refreshFailures, refresher.failures());
        chat.change(again.line, failed ? Channel::Warning : Channel::System, failed ? line("%d files could not be updated, and stay as they were: ", failed) + refresher.failure()
            : loc::tr("Ready: what this version changed, in ") + minutes(time - again.since), time, false);
        again = {};
    }

    // all the skins at once
    const Progress& p = extraction;
    if (extracting == 0) {
        const std::string now = p.total ? line("Reading all skins: %d of %d", p.doneCount, p.total) + (p.seconds > 60 ? line(", %d min left", p.seconds / 60) : "")
            : loc::tr("Reading all skins");
        if (!chatSkins) chatSkins = chat.say(Channel::System, now, time, true);
        else chat.change(chatSkins, Channel::System, now, time, true);
    } else if (chatSkins) {
        const std::string count = line(tr("%d of %d skins"), p.doneCount, p.total);
        chat.change(std::exchange(chatSkins, 0), extracting == 1 && !p.failures ? Channel::System : Channel::Warning,
            extracting == 1 ? loc::tr("Ready: ") + count + (p.failures ? line(", %d failed (extraction.log)", p.failures) : "") : loc::tr("Stopped reading: ") + count, time, false);
    }
}

void App::chatErrors() {
    const std::pair<const char*, const std::string*> all[]{{"Weapon", &weaponError}, {"Knife", &knifeError}, {"Bots", &botsError}, {"Bullet marks", &impactsError},
        {"Kill banner", &bannerError}, {"Interface", &hudError}, {"Spike", &spikeError}, {"Deathmatch", &deathmatchError}, {"Abilities", &abilitiesError}, {"Sound", &soundError}};
    for (const auto& [name, error] : all)
        if (std::string& before = chatTold[name]; before != *error) {
            before = *error;
            if (!before.empty()) chat.say(Channel::Error, std::string(loc::tr(name)) + ": " + loc::diagnostic(before), time);
        }
    // the notices of the weapons window; how a reading ended was already said
    if (std::string& before = chatTold["notice"]; before != weaponNotice) {
        before = weaponNotice;
        const bool failed = before.starts_with("The read failed");
        if (failed && time != chatSkinFailed) chat.say(Channel::Error, loc::tr("The read failed: ") + loc::diagnostic(reader.failure()), time);
        else if (!failed && !before.empty())
            chat.say(before.starts_with("Could not") || before.starts_with("The read") ? Channel::Error : Channel::System, loc::diagnostic(before), time);
    }
    // what is slow while opening, or right after a menu, is expected
    if (!playing() || ui.shopOpen || elapsed() < 5) chatCalm = time;
    if (frameGap > kLongFrame && time - chatCalm > 1 && time - chatStopped > kBetweenStops) {
        chatStopped = time;
        const Vec3 p = player.pos;
        chat.say(Channel::Warning, line(tr("The game stopped for %d ms, at %d %d %d"), int(std::lround(frameGap * 1000)), int(p.x), int(p.y), int(p.z)), time);
    }
}

void App::chatRounds() {
    if (drill) {
        const bool waits = drill->wait() > 0;
        if (std::exchange(chatFrom.waits, waits) && !waits) {
            chatFrom.board = scoreboard;
            chatFrom.at = matchTime;
        }
        const std::string news = drill->news().text;
        if (std::exchange(chatFrom.news, news) != news && !news.empty()) {
            const auto score = drill->score();
            if (deathmatch()) chat.say(Channel::Match, std::string(tr("Deathmatch")) + ": " + tr(news) + ", " + chatNumbers(matchTime - chatFrom.at), time);
            else chat.say(Channel::Match, std::string(drill->news().good ? tr("Round won") : tr("Round lost")) + (score ? line(" %d-%d", score->first, score->second) : "") + ": " + chatNumbers(matchTime - chatFrom.at), time);
        }
    }
    if (rhythm)
        if (const bool ended = rhythm->ended(); std::exchange(chatFrom.songEnded, ended) != ended && ended) {
            const RhythmStage::Standing s = rhythm->standing();
            chat.say(Channel::Match, s.title + line(tr(": %d points, %.1f%% accuracy, best combo %d, %d missed"), s.score, s.accuracy * 100, s.bestCombo, s.misses), time);
        }
}

// Whether the chat has its place: over the game, but not over a menu or the editor of drills.
bool App::chatShows() const { return gameHud.art.ready() && !ui.menuOpen && !editor && !(rhythm && rhythm->isEditing()); }

// Whether new messages come up: as in the game, not without the HUD.
bool App::chatPopups() const { return settings.showHud > 0 && settings.showChat > 0; }

void App::hudChat() {
    const auto& keys = settings.keys.t[ActChat];
    gameHud.drawChat(chat, chatOpen, chatPopups(), loc::tr("Mouse wheel scrolls, ") + loc::keyLabel(keyName(keys[0] ? keys[0] : keys[1])) + loc::tr(" closes"));
}
