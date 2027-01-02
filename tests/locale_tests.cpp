#include "app/locale.h"
#include "app/locale_diagnostic.h"
#include "app/menu/play_layout.h"
#include "game/drills/drill_code.h"
#include "game/settings/settings.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

#define CHECK(x) do { if (!(x)) { std::cerr << "line " << __LINE__ << ": " << #x << '\n'; return 1; } } while (false)

int main() {
    using namespace std::string_view_literals;
    using P = loc::Preference;
    for (bool systemRussian : {false, true}) {
        loc::apply(P::System, systemRussian);
        CHECK(loc::russian() == systemRussian);
        loc::apply(P::English, systemRussian);
        CHECK(!loc::russian() && loc::tr("Language") == "Language"sv);
        loc::apply(P::Russian, systemRussian);
        CHECK(loc::russian() && loc::tr("Language") == "Язык"sv);
    }
    CHECK(loc::tr("LEAVE MATCH") == "ВЫЙТИ ИЗ МАТЧА"sv);
    CHECK(loc::tr("QUIT GAME") == "ВЫЙТИ ИЗ ИГРЫ"sv);
    CHECK(loc::keyLabel("Down") == "Стрелка вниз" && loc::keyLabel("Left") == "Стрелка влево");
    CHECK(loc::keyLabel("Mouse Wheel Up") == "Колесо вверх");
    CHECK(loc::keyLabel("Right") == "Стрелка вправо" && loc::tr("Right") == "Правая"sv);
    CHECK(loc::tr("SMGs") == "ПП"sv && loc::tr("Shotguns") == "Дробовики"sv);
    CHECK(loc::tr("Sniper Rifles") == "Снайперские винтовки"sv && loc::tr("Rifles") == "Винтовки"sv);
    CHECK(loc::tr("Machine Guns") == "Пулемёты"sv && loc::tr("Melee") == "Ближний бой"sv);
    CHECK(loc::tr("Agent") == "Агент"sv && loc::tr("Skins") == "Скины"sv);
    CHECK(loc::crosshairLine("Inner", " Line Length") == "Длина внутренних линий");
    CHECK(loc::crosshairLine("Outer", " Lines") == "Внешние линии");
    CHECK(loc::goalText(21) == "21 убийство до победы" && loc::goalText(22) == "22 убийства до победы");
    CHECK(loc::goalText(11) == "11 убийств до победы" && loc::botDifficulty("Gold") == "сложность ботов: Золото, ");
    CHECK(loc::tr(siteTitle("A")) == "ТОЧКА A");
    CHECK(loc::diagnostic("The game file reader was not found.") == "Модуль чтения игровых файлов не найден.");
    CHECK(loc::diagnostic("Could not use it: The game file reader was not found.") == "Не удалось использовать: Модуль чтения игровых файлов не найден.");
    CHECK(loc::tr("GETTING THE GAME READY") != "GETTING THE GAME READY"sv);
    CHECK(loc::tr(nullptr) == nullptr);
    CHECK(loc::diagnostic("missing animation Проверь меня").ends_with("Проверь меня"));
    CHECK(loc::diagnostic("bad file Ёж.txt").ends_with("Ёж.txt"));
    CHECK(loc::diagnostic("Unknown platform error 0xdeaf") == "Unknown platform error 0xdeaf");
    CHECK(loc::tr("Моя тренировка") == "Моя тренировка"sv);
    CHECK(loc::tr(std::string_view("not in dictionary")) == "not in dictionary");
    CHECK(loc::wide("Ёж 🦔") == L"Ёж 🦔");
    auto positions = [](int n) { return loc::count(n, "position", "positions", "позиция", "позиции", "позиций"); };
    CHECK(positions(1) == "1 позиция" && positions(2) == "2 позиции" && positions(0) == "0 позиций");
    CHECK(positions(11) == "11 позиций" && positions(14) == "14 позиций" && positions(21) == "21 позиция");
    loc::apply(P::English, true);
    CHECK(loc::keyLabel("Down") == "Down" && loc::tr(siteTitle("B")) == "B SITE");
    CHECK(positions(1) == "1 position" && positions(23) == "23 positions");
    CHECK(loc::goalText(40) == "40 kills to win" && loc::crosshairLine("Outer", " Line Length") == "Outer Line Length");
    loc::apply(P::Spanish, false);
    CHECK(loc::diagnostic("Could not use it: fixture.xyz") == "No se pudo usar: fixture.xyz");
    CHECK(loc::count(2, "place", "places", "", "", "") == "2 lugares");
    CHECK(loc::tr(" (Copy)") != " (Copy)"sv);
    loc::apply(P::English, false);

    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / (L"ValEngine_Язык_" + std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); } } cleanup{root};
    const auto file = root / L"Настройки.ini";
    Settings settings;
    CHECK(!loadSettings(settings, file) && settings.language == P::System);
    CHECK(loc::readPreference(file) == P::System);
    { std::ofstream out(file); out << "\xef\xbb\xbflanguage=ru\n"; }
    CHECK(loadSettings(settings, file) && settings.language == P::Russian && loc::readPreference(file) == P::Russian);
    { std::ofstream out(file); out << "sens=0.25\nlanguage=xx\n"; }
    CHECK(loadSettings(settings, file) && settings.sens == .25f && settings.language == P::System);
    for (P selected : {P::Russian, P::English, P::System, P::Chinese, P::Portuguese, P::Spanish, P::French}) {
        settings.language = selected;
        settings.crosshairs[0].name = "Ёжик";
        CHECK(saveSettings(settings, file));
        CHECK(loc::readPreference(file) == selected);
        Settings reopened;
        CHECK(loadSettings(reopened, file) && reopened.language == selected && reopened.crosshairs[0].name == "Ёжик");
    }
    { std::ofstream out(file); out << "language=2\nsound_effects_volume=0.25\nvoice_over_volume=0.4\nui_volume=0.3\nhrtf=1\n"; }
    Settings upstream;
    CHECK(loadSettings(upstream, file) && upstream.language == P::Chinese);
    CHECK(upstream.effectsVolume == .25f && upstream.voiceVolume == .4f && upstream.uiVolume == .3f && upstream.hrtf == 1);
    CHECK(loc::readPreference(file) == P::Chinese);
    loc::apply(P::Chinese, true);
    CHECK(loc::count(2, "path", "paths", "", "", "") == "2 条路线");
    CHECK(loc::count(3, "STEP", "STEPS", "", "", "") == "3 个路径点");
    CHECK(loc::tr("GENERAL") == ::tr("GENERAL") && std::string_view(::tr("GENERAL")) == "常规");
    loc::apply(P::Russian, false);
    CHECK(loc::tr("Language") == ::tr("Language") && std::string_view(::tr("Language")) == "Язык");
    DrillPlan p, q;
    p.map = "Ascent"; p.title = "Ёжик у выхода"; p.spots.emplace_back();
    const auto drill = root / L"Проверка.drill";
    CHECK(savePlan(p, drill) && loadPlan(q, drill) && q.title == p.title);
    const auto list = savedDrills(root, p.map);
    CHECK(list.size() == 1 && list[0].name == p.title);
    CHECK(play_menu::loadSelection(q, list[0], p.map));
    const DrillPlan snapshot = q;
    for (int change = 0; change < 4; ++change) {
        DrillPlan other = p;
        if (change == 0) other.defense = true;
        if (change == 1) other.map = "Triad";
        if (change == 2) other.title = "Отмена";
        if (change == 3) other.spots.clear();
        CHECK(savePlan(other, drill) && !play_menu::loadSelection(q, list[0], p.map));
    }
    CHECK(fs::remove(drill) && !play_menu::loadSelection(q, list[0], p.map));
    CHECK(snapshot.title == p.title && play_menu::canLaunch(snapshot, p.map, false));
    std::string why;
    CHECK(readDrillCode(writeDrillCode(p), q, why) && q.title == p.title);
}
