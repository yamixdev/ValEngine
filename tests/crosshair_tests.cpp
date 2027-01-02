// Crosshair import code, stroke geometry, sensitivity, keys and the settings file.
#include "game/settings/settings.h"
#include "app/menu/profile_name_edit.h"
#include <cmath>
#include <cstdio>
#include <fstream>
static int failures = 0;

static void verifies(const char* n, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", n);
    failures += !ok;
}

static bool nearby(float a, float b, float e = 1e-3f) { return std::fabs(a - b) < e; }

int main() {
    std::string e;
    Crosshair c;
    verifies("default becomes 0;P", writeCode(c) == "0;P");
    // Public codes: importing and exporting returns the same code.
    for (const char* k : {"0;s;1;P;c;5;o;1;f;0;m;1;0l;2;0v;2;0g;1;0o;0;0a;1;0f;0;1b;0;S;c;5;s;0.7;o;1",
        "0;P;h;0;0l;4;0o;0;0a;1;0f;0;1b;0", "0;P;c;8;u;00FFAAFF;h;0;b;1;0t;1;0l;3;0o;2;0a;1;0f;0;1b;0",
        "0;p;0;s;1;P;c;1;A;c;4;d;1;z;3;0b;0;1b;0"}) {
        Crosshair n;
        const bool wasRead = parseCode(k, n, e);
        const std::string s = writeCode(n);
        std::printf("      %s\n      %s\n", k, s.c_str());
        verifies("round trip", wasRead && s == k);
    }
    verifies("reads the first", parseCode(" 0;s;1;P;c;5;o;1;f;0;m;1;0l;2;0v;2;0g;1;0o;0;0a;1;0f;0;1b;0;S;c;5;s;0.7;o;1 \n", c, e)
        && c.advanced && !c.fadeOnShot && c.primary.noMinError && c.primary.inside.length == 2 && !c.primary.outside.shows
        && nearby(c.scope.size, .7f) && c.primary.finalColor() == 0x00FFFF && c.scope.finalColor() == 0x00FFFF);
    verifies("unknown key comes back on export", parseCode("0;P;c;1;xy;7", c, e) && writeCode(c) == "0;P;c;1;xy;7");
    const std::string before = writeCode(c);
    for (const char* k : {"", "abc", "1;P", "0;P;c", "0;P;c;99", "0;P;0l;-3", "0;P;0a;x", "0;P;P", "0;P;u;12", "0;P;0t;nan"})
        verifies(k, !parseCode(k, c, e) && !e.empty() && writeCode(c) == before);

    CrosshairLayer m;
    m.outside.shows = false;
    m.inside.thickness = 2;
    m.inside.length = 6;
    m.inside.offset = 3;
    m.inside.shot = false;
    auto t = crosshairStrokes(m, 960, 540, 50, 50, 0, 1);
    verifies("four symmetric lines", t.size() == 4 && t[0].x0 == 963 && t[0].x1 == 969 && t[1].x0 == 951 && t[1].x1 == 957
        && t[0].y0 == 539 && t[0].y1 == 541 && t[2].y0 == 543 && t[3].y1 == 537);
    verifies("only the top one fades", crosshairStrokes(m, 960, 540, 0, 0, 0, 0).size() == 3);
    m.inside.shot = true;
    verifies("error spreads the lines", crosshairStrokes(m, 960, 540, 4, 9, 4, 1)[0].x0 == 967);
    m.noMinError = true;
    verifies("without the minimum error", crosshairStrokes(m, 960, 540, 4, 9, 4, 1)[0].x0 == 963);
    m.inside.movement = true;
    m.inside.movementScale = 2;
    verifies("multiplied movement error", crosshairStrokes(m, 960, 540, 4, 9, 4, 1)[0].x0 == 981);
    m.point = true;
    verifies("dot in the center", crosshairStrokes(m, 960, 540, 0, 0, 0, 1).back().x0 == 959);
    const Jump s = weaponJump("Vandal");
    verifies("shot jump returns before the next", nearby(openness(s, .25f, 0, 9.75f), .75f)
        && nearby(openness(s, .25f, 1 / 9.75f, 9.75f), .25f));

    // 360 degrees with 0.4: 360 / (0.4 * 0.07) = 12857 counts, 40.8 cm at 800 DPI.
    verifies("sensibilidade", nearby(360 / degreesPerCount(.4f, 1, 1), 12857.1f, 1));
    verifies("cm per turn at 800 DPI", nearby(360 / degreesPerCount(.4f, 1, 1) / 800 * 2.54f, 40.82f, .02f));
    verifies("aiming divides by the zoom", nearby(degreesPerCount(.4f, 1, 2.5f) * 2.5f, .028f));

    Keys q;
    q.bind(ActJump, 1, kWheelDown);
    verifies("two slots", q.t[ActJump][0] == ' ' && q.t[ActJump][1] == kWheelDown);
    q.bind(ActCrouch, 1, ' ');
    verifies("repeated key leaves the other action", q.t[ActJump][0] == 0 && q.t[ActCrouch][1] == ' ');
    Keys wheel;
    verifies("the wheel changes the weapon, as the game comes", wheel.t[ActNextWeapon][0] == kWheelUp && wheel.t[ActPreviousWeapon][0] == kWheelDown);
    const std::array<bool, 3> all{true, true, true}, noPrimary{false, true, true};
    verifies("next weapon: primary, secondary, knife, and it stops", slotAfter(0, 1, false, all) == 1 && slotAfter(1, 1, false, all) == 2
        && slotAfter(2, 1, false, all) == 2);
    verifies("previous weapon: the other way", slotAfter(2, -1, false, all) == 1 && slotAfter(1, -1, false, all) == 0 && slotAfter(0, -1, false, all) == 0);
    verifies("around the inventory", slotAfter(2, 1, true, all) == 0 && slotAfter(0, -1, true, all) == 2);
    verifies("without a primary weapon, it is skipped", slotAfter(1, -1, false, noPrimary) == 1 && slotAfter(1, -1, true, noPrimary) == 2
        && slotAfter(2, 1, true, noPrimary) == 1);
    wheel.bind(ActJump, 1, kWheelDown);
    wheel.bind(ActNextWeapon, 0, kWheelDown);
    verifies("the wheel leaves the jump for the weapons", !wheel.t[ActJump][1] && wheel.t[ActNextWeapon][0] == kWheelDown);
    Toggle a;
    verifies("toggle", a.step(true, true) && a.step(true, true) && a.step(false, true) && !a.step(true, true)
        && !a.step(false, true));
    Toggle g;
    verifies("hold", g.step(true, false) && !g.step(false, false));

    Settings x, y;
    verifies("VSync defaults to off", x.vsync == 0 && y.vsync == 0);
    x.vsync = 1;
    x.gameFps = 120;
    x.menuFps = 30;
    x.sens = .314f;
    x.adsSens = 1.2f;
    x.toggleCrouch = 1;
    q.bind(ActPreviousWeapon, 0, kWheelUp);
    x.keys = q;
    x.crosshairs.push_back(c);
    x.crosshairs[1].name = "Pro 1";
    x.currentCrosshair = 1;
    const char* file = "crosshair_tests.ini";
    verifies("saves and reads the settings", saveSettings(x, file) && loadSettings(y, file) && nearby(y.sens, .314f)
        && y.vsync == 1 && y.gameFps == 120 && y.menuFps == 30
        && nearby(y.adsSens, 1.2f) && y.toggleCrouch == 1 && y.keys.t == q.t && y.crosshairs.size() == 2
        && y.crosshair().name == "Pro 1" && writeCode(y.crosshair()) == before);
    ProfileNameEdit shortName("Pro 1");
    verifies("short profile name has the ordinary input capacity", shortName.size() == 48 && std::string(shortName.data()) == "Pro 1");
    const std::string russianName = "Длинное русское название прицела из импортированных настроек";
    ProfileNameEdit longName(russianName);
    verifies("long UTF-8 profile names are not truncated in the editor",
        longName.size() == russianName.size() + 1 && std::string(longName.data()) == russianName);
    x.crosshairs[1].name = longName.data();
    verifies("long UTF-8 profile names survive settings save/load", saveSettings(x, file) && loadSettings(y, file) && y.crosshair().name == russianName);
    { std::ofstream legacy(file); legacy << "menu_fps=45\n"; }
    Settings oldSettings;
    verifies("old settings keep VSync off", loadSettings(oldSettings, file) && oldSettings.vsync == 0 && oldSettings.menuFps == 45);
    const std::string text = settingsText(y);
    verifies("what goes in the file is the same after reading it", text == settingsText(x));
    y.botsRank = y.botsRank > 0 ? 0.f : 1.f;
    verifies("the difficulty of the bots is part of it", settingsText(y) != text);
    // a file from before the two actions
    const auto old = [&](const char* lines) {
        std::ofstream(file) << lines;
        Settings s;
        loadSettings(s, file);
        return std::array{s.keys.t[ActNextWeapon][0], s.keys.t[ActPreviousWeapon][0], s.keys.t[ActJump][1]};
    };
    verifies("older settings: a free wheel changes the weapon", old("key.jump=32 0\n") == std::array{kWheelUp, kWheelDown, 0});
    verifies("older settings: with the jump on the wheel, nothing changes", old("key.jump=32 257\n") == std::array{0, 0, kWheelDown});
    std::remove(file);
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
