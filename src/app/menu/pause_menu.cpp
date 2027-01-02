// The menu over the match, which is also the main menu: the bar with its pages, and the page of the match itself. Each other page has
// a file of its own.
#include "app/app.h"
#include "app/locale.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cctype>
#include <iterator>

void App::say(MenuKit::Cue cue) {
    if (test.on) cuesSaid += std::to_string(int(cue)) + ' ';
    if (const size_t k = size_t(cue - HudArt::MenuHover); cue >= HudArt::MenuHover && k < program.menuSounds.size()) program.menuSound.play(program.menuSounds[k], 0, false, 1, AudioBus::Ui);
}

void App::menuSounds() {
    program.menuSound.mono(settings.mono());
    if (!program.menuSounds.empty()) program.menuSound.update({test.on ? test.volume : settings.volume, settings.effectsVolume, settings.uiVolume, settings.voiceVolume});
    if (!level.isMenu && ui.menuOpen != menuWasOpen) say(ui.menuOpen ? HudArt::PanelOpen : HudArt::PanelClose);
    const bool shops = ui.shopOpen && !ui.menuOpen;
    if (shops != shopWasOpen) say(shops ? HudArt::ShopOpen : HudArt::ShopClose);
    menuWasOpen = ui.menuOpen;
    shopWasOpen = shops;
}

void App::drawMenu() {
    struct Entry {
        const char* name;
        int page;
        void (App::*draw)();
    };
    static constexpr Entry kEntries[]{{trLater("MATCH"), MatchPage, &App::matchPage}, {trLater("COLLECTION"), CollectionPage, &App::collectionPage},
        {trLater("GENERAL"), GeneralPage, &App::generalPage}, {trLater("CONTROLS"), ControlsPage, &App::controlsPage}, {trLater("CROSSHAIR"), CrosshairPage, &App::crosshairPage},
        {trLater("VIDEO"), VideoPage, &App::videoPage}, {trLater("AUDIO"), AudioPage, &App::audioPage}, {trLater("MODS"), ModsPage, &App::modsPage}};
    const bool playing = level.isMenu && page == MatchPage;
    kit.begin("menu", 0);  // the room is behind it; over a match, some of the match is still seen
    showcase.coverWanted = kMenuCover;
    showcase.room.aside = showcase.room.panels = showcase.room.platform = 0;
    std::vector<const char*> names;
    // The room used to preview the interface has no collection or game assets.
    std::vector<int> pages;
    int selected = 0;
    for (const Entry& e : kEntries) {
        if (options.preview && e.page == CollectionPage) continue;
        if (page == e.page) selected = int(names.size());
        pages.push_back(e.page);
        names.push_back(e.page == MatchPage && level.isMenu ? tr("PLAY") : tr(e.name));
    }
    if (kit.tabs(names, selected)) {
        page = pages[size_t(selected)];
        ui.captureAction = -1;
    }
    std::string where = tr("BACK");  // in the Collection, it says what is open
    if (page == CollectionPage) where = shelf.agents ? tr("AGENT") : shelf.weapon.empty() ? tr("COLLECTION") : shelf.weapon == kKnife ? tr("MELEE") : tr(shelf.weapon);
    where = upperCase(where);
    const bool inside = page == CollectionPage && (!shelf.weapon.empty() || shelf.agents);
    if (!playing && kit.back(inside && !shelf.weapon.empty() && shelf.weapon != kKnife ? where.c_str() : loc::tr(where.c_str()))) {
        if (inside) {
            shelf.weapon.clear();
            shelf.agents = false;
        } else if (level.isMenu) page = MatchPage;
        else ui.menuOpen = false;
    }
    const auto closes = [&] {
        if (level.isMenu) page = MatchPage;
        else ui.menuOpen = false;
    };
    // apart from the page: it stays where it is when the page changes
    if (!playing && !inside
        && kit.bottom(loc::tr(level.isMenu ? "BACK TO PLAY" : page == MatchPage ? "RESUME" : page == CollectionPage ? "CLOSE COLLECTION" : "CLOSE SETTINGS"), 0, MenuKit::Look::Main)) closes();

    // what was seen goes away before what was chosen comes
    constexpr double kLeaves = .07;
    const View wanted{page, subpage, shelf};
    if (time - seenAt > .1 || wanted.key() == seen.key() || (leftAt >= 0 && time - leftAt >= kLeaves)) {
        if (wanted.key() == seen.key() && leftAt >= 0) keepsSubtabs = false;
        seen = wanted;
        leftAt = -1;
    } else if (leftAt < 0) {
        leftAt = time;
        keepsSubtabs = wanted.whole() == seen.whole();
    }
    seenAt = time;
    const bool leaves = leftAt >= 0;
    if (leaves) {
        page = seen.page;
        subpage = seen.subpage;
        shelf = seen.shelf;
    }
    const int current = page;
    if (page != CollectionPage || (shelf.weapon.empty() && !shelf.agents)) showcase.behindWanted.clear();
    kit.body(seen.key(), false, leaves ? float((time - leftAt) / kLeaves) : 0, keepsSubtabs);
    if (leaves) ImGui::BeginDisabled();
    (this->*(level.isMenu && page == MatchPage ? &App::playPage : kEntries[current].draw))();
    if (leaves) {
        ImGui::EndDisabled();
        page = wanted.page;
        subpage = wanted.subpage;
        shelf = wanted.shelf;
    } else if (kit.picked() >= 0) subpage[size_t(current)] = kit.picked();
    if (const std::string now = readingLine(); !now.empty())
        kit.art.text(HudArt::Regular, 9, {24, 1050}, now, MenuKit::cream(.5f));
    kit.end();
}

void App::go(const std::wstring& map, const std::filesystem::path& toPlay, std::optional<DrillPlan> plan, bool toDeathmatch) {
    if (editor) {
        editor->save();
        if (editor->failed) return tellOfDrills(loc::tr("Could not save it in the drills folder."));
    }
    if (map != L"Menu") say(HudArt::MapEntered);  // it goes on while the place opens
    program.next = Program::Next{map, toPlay, std::move(plan), toDeathmatch};
    ui.quit = true;
}

void App::restartMatch() {
    backToStart();
    stepTime = 0;
    ui.menuOpen = false;
    if (weapon.ready()) weapon.reset();
    if (rhythm) rhythm->restart();
    weapon.clearKills();
    restartBots();
}

// The column on the left: what is being played and the ways out of it.
void App::matchSide() {
    std::string title = drill || editor ? drillTitle : rhythm ? "Rhythm" : level.isSkinsRange ? "Skins range" : textOf(level.name);
    if (!drill && !editor)
        for (char& c : title) c = char(std::toupper(static_cast<unsigned char>(c)));
    kit.sideTitle(editor ? loc::tr("EDITING") : loc::tr("PLAYING"), drill || editor || (!rhythm && !level.isSkinsRange) ? title : loc::tr(title));
    if (!editor && kit.side(loc::tr("RESTART"))) restartMatch();
    if (!options.preview && kit.side(loc::tr("LEAVE MATCH"))) go(L"Menu");
    if (kit.side(loc::tr("QUIT GAME"))) kit.ask("quit");
    updateButton(true);
    kit.sideGap(18);
    if (kit.confirm("quit", loc::tr("QUIT GAME"), loc::tr("Close ValEngine? Your settings and your weapons are saved."), loc::tr("QUIT"))) ui.quit = true;
}

void App::matchPage() {
    matchSide();
    if (!hasWeapons) return;
    const char* own = rhythm ? tr("SONGS") : editor ? tr("DRILL") : takesDrills() ? tr("ATTACK") : level.isSkinsRange ? tr("BOTS") : nullptr;
    std::vector<const char*> names;
    if (own) names.push_back(loc::tr(own));
    const bool hasOptions = takesDrills() && !editor;
    if (hasOptions) names.insert(names.end(), {tr("DEFENSE"), tr("DEATHMATCH"), tr("OPTIONS")});
    names.push_back(tr("SKIN TEST"));
    int& sub = subpage[MatchPage];
    sub = std::clamp(sub, 0, int(names.size()) - 1);
    kit.subtabs(names, sub);
    if (sub == int(names.size()) - 1) return skinTestRows();
    if (sub == 2) return deathmatchPage();
    if (sub == 3) {
        kit.beginList("options", MenuKit::kUnderSubtabs);
        kit.section(loc::tr("DRILLS"));
        drillRows();
        return kit.endList();
    }
    if (rhythm) {
        if (rhythm->drawSongs(kit, settings)) ui.menuOpen = false;
        return;
    }
    if (takesDrills()) return drillsPage();
    kit.beginList("match", MenuKit::kUnderSubtabs);
    rangeRows();
    kit.endList();
}

void App::abilityRow() {
    kit.onOff(tr("Infinite Abilities"), settings.endlessAbilities,
        tr("Off, abilities are spent and recharge as they do in a match. On, they never run out."));
}

void App::rangeRows() {
    kit.section(tr("BOTS"));
    std::vector<std::string> guns{tr("Random")};
    for (int g = 0; g < kBotGuns; g++) guns.push_back(tr(gunName(BotGun(g))));
    int gun = int(settings.botsGun) + 1;
    if (kit.dropdown(tr("Weapon"), gun, guns)) {
        settings.botsGun = float(gun - 1);
        restartBots();
    }
    kit.onOff(tr("Armor"), settings.botsArmor);
    kit.onOff(tr("Headshot Only"), settings.headshotOnly, tr("Only headshots deal damage to bots."));
    kit.onOff(tr("Show Hitboxes"), settings.botsHitboxes);
    abilityRow();
}

// What some skins react to, without playing a whole match.
void App::skinTestRows() {
    auto& q = Weapon::match;
    Weapon& inHand = hand == 2 ? knife : weapon;
    kit.beginList("skin test", MenuKit::kUnderSubtabs);
    kit.section(loc::tr("KILLS"));
    kit.onOff(loc::tr("Loop Kills From 1 to 5"), settings.loopKills, loc::tr("After the ace, the next kill is the first again. Off: the kills keep counting up."));
    if (inHand.ready())
        if (const int which = kit.actions(loc::tr("Simulate a kill with what is in the hand"), "", {loc::tr("KILL"), loc::tr("HEADSHOT"), loc::tr("RESET")}); which == 2) weapon.clearKills();
        else if (which >= 0) {
            ui.menuOpen = false;
            q.victim = botRenderer.agents.anyPortrait();
            celebrateKill(inHand, which == 1);
        }
    kit.section(loc::tr("MATCH STATE THAT SOME SKINS REACT TO"));
    kit.onOff(loc::tr("MVP: Leading in Kills"), q.mvp);
    kit.onOff(loc::tr("Round Has Started"), q.started);
    kit.onOff(loc::tr("Next Kill Is the Last of the Round"), q.last);
    kit.slider(loc::tr("Kills in the Match"), q.total, 0, 40);
    kit.slider(loc::tr("Kills This Round"), q.inRound, 0, 10);
    kit.endList();
}
