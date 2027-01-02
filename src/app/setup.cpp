#include "app/setup.h"
#include "game/ui/language.h"
#include "app/app.h"
#include "app/locale.h"
#include "app/hud_style.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <imgui_impl_dx11.h>

static std::unique_ptr<GameReader> setupReader(const std::filesystem::path& data, size_t index) {
    const std::wstring log = L"setup" + std::to_wstring(index + 1) + L".log";
    return std::make_unique<GameReader>(data, log.c_str());
}

Setup::Setup(const std::filesystem::path& data, bool ascentComes) : data_(data) {
    const auto add = [&](const char* name, std::vector<std::string> args, int parts = 1) {
        jobs.push_back({name, "", std::move(args), parts, 0, Waiting, setupReader(data, jobs.size())});
    };
    const auto file = [&](const char* name) { return textOf(data / name); };
    if (!App::isCurrent(data / "Game.hud", HudArt::kVersion)) add("Interface", {"hud", file("Game.hud")});
    // one that can still be read is read again while playing, if it is old (Refresher)
    const auto opens = [&](const char* name) {
        return std::any_of(std::begin(kMapVersions), std::end(kMapVersions), [&](const char* v) { return App::isCurrent(data / name, v); });
    };
    if (!ascentComes && !opens("Ascent.map")) add("Ascent", {"map", "Ascent", file("Ascent.map")});
    if (!opens("Sky.map")) add("Sky", {"sky", file("Sky.map")});
    std::error_code e;
    bool pictures = App::isCurrent(SkinPictures::file(data / "icons", App::kKnife), SkinPictures::kVersion);
    for (const auto& w : catalog()) pictures = pictures && App::isCurrent(SkinPictures::file(data / "icons", w.name), SkinPictures::kVersion);
    pictures = pictures && App::isCurrent(SkinPictures::file(data / "icons", SkinPictures::kWallpapers), SkinPictures::kVersion);
    if (!pictures) add("Collection", {"icons", textOf(data)});
    if (!App::isCurrent(data / "Bot.bot", BotRenderer::kVersion)) add("Bots", {"bot", file("Bot.bot")});
    if (!App::isCurrent(data / "Spike.spike", SpikeView::kVersion)) add("Spike", {"spike", file("Spike.spike")});
    if (!App::isCurrent(data / "Deathmatch.dm", DeathmatchView::kVersion)) add("Deathmatch", {"deathmatch", file("Deathmatch.dm")});
    if (!App::isCurrent(data / "Jett.abilities", AbilityView::kVersion)) add("Abilities", {"abilities", "Wushu", file("Jett.abilities")});
    // in groups, because each reader takes one weapon at a time
    struct Group {
        const char* name;
        std::vector<std::string> weapons;
    } groups[] = {{"Sidearms", {}}, {"SMGs, shotguns and heavy weapons", {}}, {"Rifles, snipers and knife", {"Knife"}}};
    for (const auto& w : catalog()) {
        const std::string kind = w.category;
        groups[kind == "Sidearms" ? 0 : kind == "Rifles" || kind == "Sniper Rifles" ? 2 : 1].weapons.push_back(w.name);
    }
    for (const Group& g : groups) {
        std::vector<std::string> args{"weapons", textOf(data)};
        for (const std::string& name : g.weapons)
            if (!App::isCurrent(data / (name + ".weapon")) || !std::filesystem::exists(data / (name + ".skins"), e)) args.push_back(name);
        if (args.size() > 2) add(g.name, args, int(args.size()) - 2);
    }
}

void Setup::step(double time) {
    if (time - checked_ < .2) return;
    checked_ = time;
    // Every reader opens the game in the same way. Until one of them gets there the others wait: if it does not, they would all say the same.
    const auto fail = [&](Job& j) {
        j.state = Failed;
        if (!opened_) blocked_ = j.now;
    };
    int reading = 0;
    for (Job& j : jobs) {
        if (j.state != Reading) continue;
        const int r = j.reader->check();
        const auto& log = j.reader->log();
        j.done = std::min(j.parts, int(std::count_if(log.begin(), log.end(), [](const auto& l) { return l.find("Skin list ready") != l.npos; })));
        for (size_t i = log.size(); i--;)
            if (const std::string l = screenLogLine(log[i]); !l.empty()) {
                const size_t from = l.starts_with("[") && l.find("] ") != l.npos ? l.find("] ") + 2 : 0;  // without the time
                j.now = l.substr(from, std::min(l.find(": ", from), l.size()) - from);  // the names of the files only matter in a failure
                break;
            }
        if (r == 2) j.now = j.reader->failure();
        opened_ = opened_ || r == 1 || std::any_of(log.begin(), log.end(), [](const auto& l) { return l.find("] Packages open") != l.npos; });
        if (r == 0) reading++;
        else if (r == 1) {
            j.state = Ready;
            j.done = j.parts;
        } else fail(j);
    }
    const int together = opened_ ? 4 : 1;
    for (Job& j : jobs) {
        if (blocked_) return;
        if (j.state != Waiting || reading >= together) continue;
        if (j.reader->init(j.args)) {
            j.state = Reading;
            reading++;
        } else {
            // Keep the source label until the error is displayed.
            j.now = j.reader->available() ? "Could not start the reader. Is there space left on the disk?"
                : "The reader was not built. See Build in README.md";
            fail(j);
        }
    }
}

void Setup::retry() {
    blocked_.reset();
    size_t index = 0;
    for (Job& j : jobs) {
        if (j.state == Failed) {
            j.state = Waiting;
            j.now.clear();
            j.done = 0;
        }
        // Even jobs that never started looked for the executable when setup first opened.
        if (j.state == Waiting && !j.reader->available()) j.reader = setupReader(data_, index);
        ++index;
    }
}

bool Setup::finished() const {
    return std::all_of(jobs.begin(), jobs.end(), [](const Job& j) { return j.state == Ready; });
}

bool Setup::failed() const {
    if (blocked_) return true;
    bool any = false;
    for (const Job& j : jobs) {
        if (j.state == Waiting || j.state == Reading) return false;
        any |= j.state == Failed;
    }
    return any;
}

float Setup::progress() const {
    int all = 0, done = 0;
    for (const Job& j : jobs) {
        all += j.parts;
        done += j.done;
    }
    return all ? float(done) / float(all) : 1;
}

// Display only: the raw error from the reader remains unchanged for diagnostics and control flow.
static std::string setupError(std::string text) {
    if (text.starts_with("Check the .env file: ") || text.starts_with("VAL_"))
        return loc::tr("The local resource configuration is incomplete or does not match this installation.");
    if (text.starts_with("VALORANT not found in "))
        return loc::tr("The game installation could not be found at the configured location.");
    return loc::tr(std::string_view(text));
}

// Text in the early loading screen is wrapped because it must fit even before the regular HUD is ready.
static float setupParagraph(float x, float y, float width, float size, ImU32 color, const std::string& text) {
    ImGui::GetBackgroundDrawList()->AddText(ImGui::GetFont(), size, {x, y}, color, text.c_str(), nullptr, width);
    return y + ImGui::GetFont()->CalcTextSizeA(size, 1e6f, width, text.c_str()).y;
}

// Report missing or mismatched local data without exposing configuration details in the UI.
static void drawBlocked(const std::string& why, float x, float y, float width, float u) {
    using hud::Font;
    constexpr const char* kSettings = "Check the .env file: ";  // Program.cs, in the extractor
    const bool isSettings = why.starts_with(kSettings);
    std::string text = why;
    if (text.empty()) text = "The reader stopped without saying why. The logs of the setup, in the data folder, may say more.";
    text = setupError(text);
    hud::drawLeft(Font::Text, {x, y}, 44 * u, hud::kWhite, loc::tr("SOMETHING IS MISSING"));
    y = setupParagraph(x, y + 34 * u, width, 24 * u, hud::kPale, loc::tr("The game is read from your installed VALORANT, and it could not be read:")) + 16 * u;
    const float size = 25 * u;
    text = hud::shortened(text, size, width * 2.7f);  // the message of an exception may be of any size
    y = setupParagraph(x, y, width, size, hud::kRed, text) + 32 * u;
    if (isSettings)
        y = setupParagraph(x, y, width, 23 * u, hud::kPale, loc::tr("Check your local settings, then try again. Your installed game has not been changed.")) + 36 * u;
    setupParagraph(x, y, width, 23 * u, hud::kWhite, loc::tr("Enter tries again. Esc closes."));
}

static void drawSetup(const Setup& s, double seconds) {
    using hud::Font;
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    const float u = screen.y / 1080, width = std::min(1000 * u, screen.x - 80 * u), x = (screen.x - width) / 2, right = x + width;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled({0, 0}, screen, IM_COL32(12, 14, 20, 255));
    const auto last = [&](float y, float size, ImU32 color, const std::string& text) {
        hud::drawLeft(Font::Text, {right - ImGui::GetFont()->CalcTextSizeA(size, 1e6f, 0, text.c_str()).x, y}, size, color, text.c_str());
    };
    float y = 180 * u;
    if (s.blocked()) return drawBlocked(*s.blocked(), x, y, width, u);
    hud::drawLeft(Font::Text, {x, y}, 44 * u, hud::kWhite, loc::tr(s.failed() ? "SOMETHING IS MISSING" : "GETTING THE GAME READY"));
    y = setupParagraph(x, y + 34 * u, width, 23 * u, hud::kPale,
        loc::tr(s.failed() ? "The game is read from your installed VALORANT, and part of it could not be." : "Reading the maps, the weapons and the sounds from your installed VALORANT.")) + 7 * u;
    y = setupParagraph(x, y, width, 23 * u, hud::kPale,
        loc::tr(s.failed() ? "What is ready stays ready. README.md says what is needed, in Play." : "This happens only once and takes a few minutes. Your VALORANT is never changed.")) + 30 * u;
    dl->AddRectFilled({x, y}, {right, y + 4 * u}, IM_COL32(255, 255, 255, 40));
    dl->AddRectFilled({x, y}, {x + (right - x) * s.progress(), y + 4 * u}, hud::kWhite);
    y += 14 * u;
    for (const Setup::Job& j : s.jobs) {
        y += 48 * u;
        const bool failed = j.state == Setup::Failed, waits = j.state == Setup::Waiting;
        const std::string name = hud::shortened(loc::tr(std::string_view(j.name)), 25 * u, width * .54f);
        hud::drawLeft(Font::Text, {x, y}, 25 * u, waits ? IM_COL32(236, 230, 255, 110) : hud::kWhite, name.c_str());
        const float room = width - ImGui::GetFont()->CalcTextSizeA(25 * u, 1e6f, 0, name.c_str()).x - 24 * u;
        std::string status = waits ? loc::tr("waiting") : j.state == Setup::Ready ? loc::tr("ready") : j.now.empty() ? loc::tr("starting") : setupError(j.now);
        if (j.state == Setup::Reading && j.parts > 1) status = std::to_string(j.done) + loc::tr(" of ") + std::to_string(j.parts);
        last(y, 21 * u, failed ? hud::kRed : hud::kLilac, hud::shortened(status, 21 * u, std::min(560 * u, room)));
    }
    y += 48 * u;
    if (s.failed()) setupParagraph(x, y, width, 23 * u, hud::kWhite, loc::tr("Enter tries again. Esc closes."));
    else {
        const std::string elapsed = std::to_string(int(seconds) / 60) + ":" + (int(seconds) % 60 < 10 ? "0" : "") + std::to_string(int(seconds) % 60);
        const float clockWidth = ImGui::GetFont()->CalcTextSizeA(21 * u, 1e6f, 0, elapsed.c_str()).x;
        setupParagraph(x, y, width - clockWidth - 20 * u, 21 * u, hud::kLilac, loc::tr("The agents, the voices and the banners come later, while you already play."));
        last(y + 10 * u, 21 * u, hud::kLilac, elapsed);
    }
}
// Before the map opens. False: closed by the player.
bool App::setup() {
    if (options.map.empty() || (test.on && !test.setup)) return true;
    std::error_code e;
    std::filesystem::create_directories(dataFolder, e);
    Setup s(dataFolder, mapReads.of(L"Ascent") != MapReads::State::None && level.name != L"Ascent");
    if (!s.needed()) return true;
    const double start = now();
    double saved = start;
    int shots = 0;
    while (!s.finished()) {
        ui.menuOpen = true;  // the window only gives the keys to the interface with a menu open, and Esc closes it
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        if (ui.quit) return false;
        s.step(now());
        beginInterface();
        ImGui::NewFrame();
        drawSetup(s, now() - start);
        ImGui::Render();
        renderer.targets();
        renderer.close(1);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        if (test.on && now() - saved > 5) {
            saved = now();
            renderer.saveBmp((test.folder / (L"setup" + std::to_wstring(shots++) + L".bmp")).wstring());
            if (s.failed()) return false;
        }
        if (!renderer.present(settings.vsync > 0)) return false;
        if (s.failed()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Enter)) s.retry();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) return false;
        }
        // Keep this progress screen inexpensive without adding a full sleep after a blocking Present.
        limiter.waitFor(settings.menuFps > 0 ? std::min(settings.menuFps, 60.f) : 60.f);
    }
    ui.menuOpen = false;  // Esc may have been pressed while waiting
    return true;
}

// What is still being read while one plays, so that nobody wonders why something is missing.
std::string App::reading() const {
    std::string all;
    const std::pair<bool, const char*> what[] = {{readingHud, "interface"}, {readingKnife, "knife"}, {readingHands, "hands"}, {readingAgents, "agents"},
        {readingImpacts, "bullet marks"}, {readingSurfaces, "steps"}, {readingVoices, "voices"}, {readingBanners, "kill banners"},
        {readingStats, "weapon numbers"}, {readingSky, "sky"}};
    for (const auto& [on, name] : what)
        if (on) all += (all.empty() ? "" : ", ") + std::string(loc::tr(name));
    return all;
}

std::string App::readingLine() const {
    const std::string all = reading(), again = refresher.news();
    return !all.empty() ? loc::tr("Still reading from your VALORANT: ") + all : !again.empty() ? loc::tr("Updating what comes from your VALORANT: ") + again : "";
}

void App::drawReading() {
    const std::string all = readingLine();
    if (all.empty()) return;
    const float u = ImGui::GetIO().DisplaySize.y / 1080;
    const std::string displayLine = hud::shortened(all, 22 * u, ImGui::GetIO().DisplaySize.x - 48 * u);
    hud::drawLeft(hud::Font::Text, {24 * u, 1080 * u - 24 * u}, 22 * u, hud::kPale, displayLine.c_str());
}
