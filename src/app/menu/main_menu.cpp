// Play: pick a map, explore it freely, or choose and start a specific drill.
#include "app/app.h"
#include "app/locale.h"
#include "game/ui/language.h"
#include <cctype>
#include "app/menu/play_layout.h"
#include <algorithm>
#include <string_view>

namespace {
    struct Place {
        std::wstring map;
        std::string title, about;
    };

    const std::vector<Place>& modes() {
        static const std::vector<Place> all{{L"Skins", "Skins range", "Five still targets, to try weapons and skins."},
            {L"Rhythm", "Rhythm", "Shoot the orbs of a song."}};
        return all;
    }

    // Every map of the game, and any other in the data folder.
    std::vector<MapCard> mapsIn(const std::filesystem::path& data) {
        std::vector<MapCard> r;
        std::error_code e;
        for (const auto& [map, title] : gameMaps()) r.push_back({map, title, std::filesystem::exists(data / (map + L".map"), e)});
        for (const auto& f : std::filesystem::directory_iterator(data, e)) {
            const std::wstring name = f.path().stem().wstring();
            if (f.path().extension() != L".map" || name == L"Sky" || name == L"Menu" || name == L"Skins" || name == L"Rhythm") continue;  // the sky is only a backdrop
            if (std::none_of(r.begin(), r.end(), [&](const MapCard& m) { return m.map == name; })) r.push_back({name, mapTitle(name), true});
        }
        std::sort(r.begin(), r.end(), [](const MapCard& a, const MapCard& b) { return a.title < b.title; });
        return r;
    }

    std::string drillCount(const SavedDrill& d) {
        if (d.defense) return loc::count(int(d.spots), "path", "paths", "маршрут", "маршрута", "маршрутов");
        if (inEnglish()) return std::to_string(d.spots) + (d.spots == 1 ? " position" : " positions");
        return loc::count(int(d.spots), "place", "places", "позиция", "позиции", "позиций");
    }

    std::string siteLabel(const std::string& site) {
        return loc::tr(std::string_view(siteTitle(site)));
    }
}

// The files of the game call most of the maps by another name.
std::string App::levelTitle() const {
    if (level.isSkinsRange) return tr("Skins range");
    if (level.name == L"Rhythm") return tr("Rhythm");
    if (level.isMenu) return tr("PLAY");
    return inEnglish() ? mapName(level.name) : tr(mapTitle(level.name));
}

std::string mapTitle(const std::wstring& map) {
    for (const auto& [file, title] : gameMaps())
        if (map == file) return title;
    return upperCase(textOf(map));
}

std::string mapName(const std::wstring& map) {
    std::string s = mapTitle(map);
    for (size_t i = 1; i < s.size(); i++) s[i] = char(std::tolower(static_cast<unsigned char>(s[i])));
    return s;
}

// It is here, but from a version before this one, and is being read again. One that could not be stays as it was.
bool App::updates(const std::wstring& map) const {
    return mapReads.renews(map);
}

bool App::placeCard(const std::wstring& map, ImVec2 at, ImVec2 size, const std::string& title, const std::string& about, bool isChosen, bool isHere) {
    HudArt& art = kit.art;
    ImGui::PushID(textOf(map).c_str());
    const bool chosen = kit.zone("place", at, size, nullptr, HudArt::MenuHover, HudArt::MenuClick);
    ImGui::PopID();
    const float w = kit.warm(), light = (isChosen ? 1.f : .5f + .4f * w) * (isHere ? 1.f : .35f), up = 6 * w, points = about.empty() ? 20.f : 30.f;
    art.rect(at, size, MenuKit::dark());
    art.cover(art.find("mode:" + textOf(map)), at, size, {light, light, light}, 1 + .06f * w - .03f * kit.held());
    const HudColor none = MenuKit::dark(0), full = MenuKit::dark(.95f);
    kit.skewed(at.x, at.x + size.x, at.y + size.y - std::min(size.y, 150.f), at.y + size.y, 0, {none, none, full, full});
    const std::string displayTitle = kit.shortened(HudArt::Title, points, title, size.x - 26);
    art.text(HudArt::Title, points, {at.x + 12, at.y + size.y - (about.empty() ? 42 : 84) - up}, displayTitle, MenuKit::cream());
    if (displayTitle != title && w > .3f) kit.bubble(title);
    if (!isHere) {
        const MapReads::State s = mapReads.of(map);
        const bool reads = s == MapReads::State::Reading;
        art.text(HudArt::Medium, 9, {at.x + 18, at.y + 14}, reads ? updates(map) ? tr("UPDATING") : tr("ADDING") : s == MapReads::State::Waiting ? tr("IN LINE") : s == MapReads::State::Failed ? tr("NOT ADDED: FAILED") : tr("NOT ADDED"),
            reads ? MenuKit::green() : s == MapReads::State::Failed ? MenuKit::red() : MenuKit::cream(.7f));
        if (reads) art.rect({at.x, at.y + size.y - 4}, {size.x * kit.glide("adding card", mapReads.part(), 3), 4}, MenuKit::green());
    }
    if (!about.empty()) art.text(HudArt::Regular, 11, {at.x + 12, at.y + size.y - 38 - up},
        kit.shortened(HudArt::Regular, 11, about, size.x - 24), MenuKit::cream(.6f + .3f * w));
    if (w > .01f) art.rect(at, size, MenuKit::green(.05f * w + .1f * kit.held()));
    kit.cardEdge(at, size);
    if (isChosen) {
        kit.border(at, size, MenuKit::cream());
        art.rect(at, {4, size.y}, MenuKit::green());
    }
    return chosen;
}

// Select a training, share it, or start it immediately using separate row actions.
App::CardPress App::drillCard(ImVec2 at, ImVec2 size, const SavedDrill& d) {
    HudArt& art = kit.art;
    const bool on = play_menu::canStart(d), copied = d.file == drillShared && time - drillSharedAt < 2;
    const bool selected = on && d.file == menuDrill;
    const std::string about = drillCount(d);
    const char* share = loc::tr("SHARE"), *copiedText = loc::tr("COPIED"), *startText = loc::tr("START TRAINING");
    const auto actions = play_menu::drillActions(size.x, std::max(art.measure(HudArt::Medium, 10, share).x,
        art.measure(HudArt::Medium, 10, copiedText).x), art.measure(HudArt::Medium, 10, startText).x);
    const float left = actions.details, end = actions.share, middle = at.y + size.y / 2, alpha = on ? 1.f : .4f;
    const float startX = at.x + left + end;
    CardPress press = CardPress::None;
    ImGui::BeginDisabled(!on);
    if (kit.zone("drill", at, {left, size.y}, nullptr, HudArt::MenuHover, HudArt::MenuClick)) press = CardPress::Select;
    const float w = kit.warm(), pressAmount = kit.held();
    if (kit.zone("share", {at.x + left, at.y}, {end, size.y}, nullptr, HudArt::MenuHover, HudArt::MenuClick)) press = CardPress::Share;
    const float s = kit.warm(), sHeld = kit.held();
    if (kit.zone("start", {startX, at.y}, {actions.start, size.y}, nullptr, HudArt::MenuHover, HudArt::MenuClick)) press = CardPress::Play;
    const float startWarm = kit.warm(), startHeld = kit.held();
    ImGui::EndDisabled();
    art.rect(at, size, MenuKit::cream(.08f + .05f * std::max(w, s)));
    if (selected || w > .01f) art.rect(at, {left, size.y}, MenuKit::green((selected ? .12f : 0.f) + .16f * w + .16f * pressAmount));
    if (s > .01f) art.rect({at.x + left, at.y}, {end, size.y}, MenuKit::green(.16f * s + .16f * sHeld));
    art.rect(at, {3, size.y}, selected || w > .01f ? MenuKit::green() : MenuKit::cream(.25f));
    if (selected) kit.border(at, {left, size.y}, MenuKit::green(.7f));
    art.rect({at.x + left, at.y + 10}, {1, size.y - 20}, MenuKit::cream(.25f));
    kit.middle(HudArt::Medium, 10, {at.x + left + end / 2, middle}, copied ? copiedText : share, copied ? MenuKit::green() : MenuKit::cream(alpha * (.55f + .45f * s)));

    // The Start action has its own visible button within the row and remains disabled for an empty drill.
    const ImVec2 startAt{startX + 8, at.y + 9}, startSize{actions.start - 16, size.y - 18};
    art.rect(startAt, startSize, on ? MenuKit::green(.8f + .2f * startWarm - .15f * startHeld) : MenuKit::cream(.12f));
    kit.border(startAt, startSize, on ? MenuKit::green() : MenuKit::cream(.2f));
    kit.middle(HudArt::Medium, 10, {startX + actions.start / 2, middle},
        kit.shortened(HudArt::Medium, 10, startText, startSize.x - 12), on ? MenuKit::dark() : MenuKit::cream(.4f));

    const std::string name = kit.shortened(HudArt::Medium, 13, d.name, left - 36);
    art.text(HudArt::Medium, 13, {at.x + 18, at.y + 8}, name, MenuKit::cream(alpha));
    art.text(HudArt::Regular, 10, {at.x + 18, at.y + 34}, about, MenuKit::cream(.72f * alpha));
    if (name != d.name && w > .3f) kit.bubble(d.name);
    return press;
}

void App::mapsPage() {
    using namespace play_menu;
    const Layout l = layout(kit.width());
    HudArt& art = kit.art;
    if (time - mapsRead > 2 || mapsRead == 0 || mapsEnded != mapReads.ended()) {
        mapsRead = time;
        mapsEnded = mapReads.ended();
        mapCards = mapsIn(dataFolder);
    }
    art.text(HudArt::Title, 20, {l.side, kTop}, loc::tr("SELECT MAP"), MenuKit::cream());
    if (mapCards.empty()) {
        program.map.clear();
        menuDrill.clear();
        kit.paragraph(HudArt::Regular, 11, {l.side, kMapTop}, l.maps, loc::tr("No maps available."), MenuKit::cream(.65f));
        if (kit.button(loc::tr("IMPORT DRILL CODE"), {l.stageX, kTop}, {l.launchWidth, 46})) importDrill();
        if (drillNoticeShows()) kit.paragraph(HudArt::Regular, 11, {l.stageX, kTop + 60}, l.stageWidth, drillNotice, MenuKit::cream(.75f));
        return;
    }
    std::wstring& chosen = program.map;
    if (std::none_of(mapCards.begin(), mapCards.end(), [&](const auto& m) { return m.map == chosen; })) {
        const auto first = std::find_if(mapCards.begin(), mapCards.end(), [](const MapCard& m) { return m.isHere; });
        chosen = (first == mapCards.end() ? mapCards.front() : *first).map;
        menuDrill.clear();
    }
    constexpr float tall = 90, rowStride = tall + 10;
    kit.beginArea("map choices", {l.side, kMapTop}, {l.maps, kBottom - kMapTop});
    for (int k = 0; k < int(mapCards.size()); k++) {
        const auto& [map, title, isHere] = mapCards[size_t(k)];
        const float y = kit.areaTop() + rowStride * float(k / l.mapColumns);
        if (!kit.shows(y, tall)) continue;
        if (placeCard(map, {l.side + (l.mapCardWidth + 10) * float(k % l.mapColumns), y}, {l.mapCardWidth, tall}, tr(title), "", map == chosen, isHere && !updates(map))
            && chosen != map) {
            chosen = map;
            menuDrill.clear();
        }
    }
    const int rows = (int(mapCards.size()) + l.mapColumns - 1) / l.mapColumns;
    kit.endArea(rowStride * float(rows) - 10);
    mapReads.hurry(chosen);
    for (const auto& [map, title, isHere] : mapCards)
        if (map == chosen) {
            mapDrills(map, tr(title));
            break;
        }
}

void App::mapDrills(const std::wstring& map, const std::string& title) {
    using namespace play_menu;
    const Layout l = layout(kit.width());
    HudArt& art = kit.art;
    const float wide = l.stageWidth, x = l.stageX;
    constexpr float hero = 164;
    const ImVec2 at{x, kTop}, size{wide, hero};
    art.cover(art.find("mode:" + textOf(map)), at, size);
    const HudColor none = MenuKit::dark(0), full = MenuKit::dark(.9f);
    kit.skewed(at.x, at.x + size.x, at.y + 20, at.y + size.y, 0, {none, none, full, full});
    kit.border(at, size, MenuKit::cream(.3f));
    art.text(HudArt::Title, 38, {x + 22, kTop + 26}, kit.shortened(HudArt::Title, 38, title, wide - 44), MenuKit::cream());
    if (std::any_of(mapCards.begin(), mapCards.end(), [&](const MapCard& m) { return m.map == map && !m.isHere; }) || updates(map)) {
        addMap(map, at, size);
        return;
    }
    art.text(HudArt::Medium, 13, {x + 22, kTop + 94}, loc::tr("Free exploration"), MenuKit::cream());
    const std::string description = loc::tr("Explore the map alone or create a drill.");
    const float openX = x + wide - l.launchWidth - 16;
    art.text(HudArt::Regular, 10, {x + 22, kTop + 123},
        kit.shortened(HudArt::Regular, 10, description, openX - x - 40), MenuKit::cream(.75f));
    if (kit.button(loc::tr("EXPLORE MAP"), {openX, kTop + 100}, {l.launchWidth, 46}, MenuKit::Look::Main)) go(map);

    std::array<std::vector<const SavedDrill*>, 2> sides;
    for (const SavedDrill& d : drillsOf(textOf(map))) sides[d.defense].push_back(&d);

    ImGui::PushID(textOf(map).c_str());
    float y = kTop + hero + 14;
    art.text(HudArt::Title, 23, {x, y + 6}, loc::tr("TRAINING DRILLS"), MenuKit::cream());
    const bool imports = program.side != Program::Side::Deathmatch && kit.button(loc::tr("IMPORT DRILL CODE"), {x + wide - l.launchWidth, y}, {l.launchWidth, 42});
    y += 52;
    constexpr float tabTall = 52;
    const float tab = (wide - 12) / 3;
    using Side = Program::Side;
    int tabIndex = 0;
    for (const Side side : {Side::Attack, Side::Defense, Side::Deathmatch}) {
        const bool defense = side == Side::Defense, alone = side == Side::Deathmatch;
        const ImVec2 p{x + (tab + 6) * tabIndex++, y}, s{tab, tabTall};
        if (kit.zone(alone ? "deathmatch" : defense ? "defense" : "attack", p, s, nullptr, HudArt::SubtabHover, HudArt::MenuClick) && program.side != side) {
            program.side = side;
            menuDrill.clear();
        }
        const bool open = program.side == side;
        const float lit = open ? 1.f : .5f + .3f * kit.warm();
        art.rect(p, s, MenuKit::cream(open ? .16f : .05f + .05f * kit.warm()));
        art.rect({p.x, p.y + s.y - 3}, {s.x, 3}, open ? MenuKit::green() : MenuKit::cream(.2f));
        if (alone) {
            kit.middle(HudArt::Title, 18, {p.x + s.x / 2, p.y + s.y / 2}, kit.shortened(HudArt::Title, 18, tr("DEATHMATCH"), tab - 12), MenuKit::cream(lit));
            continue;
        }
        art.image(defense ? "defenders" : "attackers", {p.x + 12, p.y + 12}, {26, 26}, MenuKit::cream(lit));
        const std::string many = std::to_string(sides[defense].size());
        const float countWidth = art.measure(HudArt::Medium, 11, many).x;
        art.text(HudArt::Title, 18, {p.x + 46, p.y + 9},
            kit.shortened(HudArt::Title, 18, loc::tr(defense ? "DEFENSE" : "ATTACK"), tab - 68 - countWidth), MenuKit::cream(lit));
        art.text(HudArt::Medium, 11, {p.x + s.x - 12 - countWidth, p.y + 17}, many, MenuKit::cream(.7f * lit));
    }
    if (program.side == Side::Deathmatch) {
        y += tabTall + 20;
        const float across = std::min(wide, 760.f);
        float down = y + kit.paragraph(HudArt::Regular, 11.5f, {x, y}, across, tr("You against 13 bots, each one for itself. A kill gives 30 bullets back to the gun in your hand, and whoever dies leaves a pack: walk over it for all your life and ammo."), MenuKit::cream(.8f)) + 18;
        kit.beginPanel("deathmatch", {x, down}, {across, 100});
        deathmatchRows();
        kit.endList();
        down += 100 + 18;
        if (kit.button(tr("PLAY DEATHMATCH"), {x, down}, {320, 56}, MenuKit::Look::Green)) go(map, {}, {}, true);
        ImGui::PopID();
        return;
    }
    y += tabTall + 12;
    if (drillNoticeShows())
        y += kit.paragraph(HudArt::Regular, 11, {x, y}, wide, drillNotice, MenuKit::cream(.75f)) + 8;

    auto& lines = sides[program.side == Side::Defense];
    std::stable_sort(lines.begin(), lines.end(), [](const SavedDrill* a, const SavedDrill* b) { return comesBefore(a->site, b->site); });
    const SavedDrill* selected = play_menu::selected(lines, menuDrill);
    if (!selected) menuDrill.clear();
    // Always a usable full-width list, not three tiny, mostly empty columns.
    // The footer is outside the scroll area so the Start button never scrolls away.
    constexpr float row = 64, apart = 6, head = 36;
    y = std::min(y, kLaunchY - 112.f);
    kit.beginArea(program.side == Side::Defense ? "defense drills" : "attack drills", {x, y}, {wide, kLaunchY - y - 14});
    float down = 0;
    std::string site;
    bool first = true;
    const SavedDrill* launch = nullptr;
    for (const SavedDrill* d : lines) {
        const std::string now = siteLabel(d->site);
        if (first || site != now) {
            if (!first) down += 8;
            first = false;
            site = now;
            const float top = kit.areaTop() + down;
            if (kit.shows(top, head)) art.text(HudArt::Title, 19, {x, top}, site, MenuKit::cream(.8f));
            down += head;
        }
        const float top = kit.areaTop() + down;
        down += row + apart;
        if (!kit.shows(top, row)) continue;
        ImGui::PushID(textOf(d->file).c_str());
        const CardPress press = drillCard({x, top}, {wide, row}, *d);
        if (press == CardPress::Select) {
            menuDrill = d->file;
            selected = d;
        } else if (press == CardPress::Share) shareDrill(d->file);
        else if (press == CardPress::Play && play_menu::canStart(*d)) launch = d;
        ImGui::PopID();
    }
    if (lines.empty())
        down = kit.paragraph(HudArt::Regular, 11.5f, {x, kit.areaTop() + 4}, wide,
            loc::tr("No drills here yet. Explore the map to make the first one."), MenuKit::cream(.65f)) + 4;
    kit.endArea(down);

    art.rect({x, kLaunchY}, {wide, kBottom - kLaunchY}, MenuKit::cream(.08f));
    const float footerWide = wide - l.launchWidth - 40;
    art.text(HudArt::Medium, 12, {x + 16, kLaunchY + 10}, loc::tr("SELECTED DRILL"), MenuKit::cream(.65f));
    const std::string selectedName = selected ? selected->name : loc::tr("Select a drill above.");
    art.text(HudArt::Medium, 15, {x + 16, kLaunchY + 36}, kit.shortened(HudArt::Medium, 15, selectedName, footerWide), MenuKit::cream());
    if (kit.button(loc::tr("START DRILL"), {x + wide - l.launchWidth - 12, kLaunchY + 16}, {l.launchWidth, 46}, MenuKit::Look::Green, selected != nullptr) && selected)
        launch = selected;
    ImGui::PopID();

    // The disk can change between list refreshes. Validate the selected file just before opening it.
    if (launch) {
        DrillPlan plan;
        if (play_menu::loadSelection(plan, *launch, textOf(map))) go(map, launch->file, std::move(plan));
        else {
            menuDrill.clear();
            drillLists.erase(textOf(map));
            tellOfDrills(loc::tr("The drill changed or is no longer available. Select it again."));
        }
        return;
    }

    // Import can invalidate the saved drill list, so do it after drawing it.
    if (!imports) return;
    if (const DrillPlan* fresh = importDrill()) {
        menuDrill.clear();
        for (const auto& [file, name, isHere] : mapCards) {
            if (textOf(file) != fresh->map) continue;
            program.map = file;
            program.side = fresh->defense ? Side::Defense : Side::Attack;
            break;
        }
    }
}

void App::addMap(const std::wstring& map, ImVec2 at, ImVec2 size) {
    HudArt& art = kit.art;
    constexpr float kButton = 240;
    const ImVec2 button{at.x + size.x - kButton - 20, at.y + size.y - 64};
    const MapReads::State s = mapReads.of(map);
    const float y = at.y + size.y + 26;
    if (s == MapReads::State::Reading) {
        kit.button((std::string(updates(map) ? tr("UPDATING") : tr("ADDING")) + "...").c_str(), button, {kButton, 46}, MenuKit::Look::Plain, false);
        art.rect({at.x, at.y + size.y - 4}, {size.x * kit.glide("adding", mapReads.part(), 3), 4}, MenuKit::green());
        art.text(HudArt::Regular, 11.5f, {at.x, y}, tr(mapReads.doing()) + "...", MenuKit::cream(.85f));
        art.text(HudArt::Regular, 11, {at.x, y + 30}, updates(map) ? tr("This version changed the maps. It opens as soon as it is read again.") : tr("You can play meanwhile. If you close the game, it starts over."), MenuKit::cream(.6f));
        return;
    }
    if (s == MapReads::State::Waiting) {
        kit.button(tr("IN LINE"), button, {kButton, 46}, MenuKit::Look::Plain, false);
        kit.paragraph(HudArt::Regular, 11.5f, {at.x, y}, size.x, tr("It starts when the one before it ends."), MenuKit::cream(.75f));
        return;
    }
    const bool failed = s == MapReads::State::Failed;
    if (kit.button(failed ? tr("TRY AGAIN") : tr("ADD MAP"), button, {kButton, 46}, MenuKit::Look::Main)) mapReads.want(map);
    if (failed) kit.paragraph(HudArt::Regular, 11.5f, {at.x, y}, size.x, tr("It could not be read: ") + tr(mapReads.failure(map)), MenuKit::red());
    else kit.paragraph(HudArt::Regular, 11.5f, {at.x, y}, size.x, tr("This map is not here yet. Adding it reads it from your VALORANT, and takes up to 550 MB of your disk."), MenuKit::cream(.75f));
}

void App::playPage() {
    using namespace play_menu;
    HudArt& art = kit.art;
    const Layout l = layout(kit.width());
    int& sub = subpage[MatchPage];
    sub = std::clamp(sub, 0, 1);
    if (kit.button(loc::tr("QUIT GAME"), {l.side, 988}, {220, 52})) kit.ask("quit");
    updateButton(false);
    const std::string version = "ValEngine " + options.version;
    art.text(HudArt::Regular, 9, {kit.width() - l.side - art.measure(HudArt::Regular, 9, version).x, 1010}, version, MenuKit::cream(.5f));
    kit.subtabs({loc::tr("MAPS"), loc::tr("MODES")}, sub);
    if (sub == 0) mapsPage();
    else {
        const float n = float(modes().size()), wide = (kit.width() - 2 * l.side - kGap * (n - 1)) / n;
        float x = l.side;
        for (const Place& p : modes()) {
            if (placeCard(p.map, {x, kTop}, {wide, kBottom - kTop}, loc::tr(std::string_view(p.title)), loc::tr(std::string_view(p.about)))) go(p.map);
            x += wide + kGap;
        }
    }

    if (kit.confirm("quit", loc::tr("QUIT GAME"), loc::tr("Close ValEngine? Your settings and your weapons are saved."), loc::tr("QUIT"))) ui.quit = true;
}
