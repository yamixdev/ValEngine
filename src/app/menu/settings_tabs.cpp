// The settings: general, controls, video and audio. The crosshair has a file of its own.
#include "app/app.h"
#include "app/locale.h"
#include "app/locale_diagnostic.h"
#include "game/settings/valorant_config.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

void App::importValorantSettings() {
    ValorantImport imported;
    std::string error;
    if (!importLatestValorantConfig(settings, imported, error)) {
        settingsNotice = error;
        settingsNoticeAt = time;
        return;
    }
    if (!test.on && !settingsFile.empty() && !saveSettings(settings, settingsFile)) {
        settingsNotice = "Imported settings are active, but could not be saved to disk.";
        settingsNoticeAt = time;
        return;
    }
    char sensBuf[32];
    std::snprintf(sensBuf, sizeof sensBuf, "%.3g", double(settings.sens));
    std::string summary = loc::tr("Imported from VALORANT: ");
    if (imported.sens) summary += std::string(loc::tr("sens ")) + sensBuf;
    if (imported.crosshairs > 0)
        summary += (imported.sens ? ", " : "") + loc::count(imported.crosshairs, "crosshair", "crosshairs", "прицел", "прицела", "прицелов");
    if (imported.keys > 0)
        summary += (imported.sens || imported.crosshairs > 0 ? ", " : "") + loc::count(imported.keys, "custom key", "custom keys", "своё назначение", "своих назначения", "своих назначений");
    if (!imported.sens && imported.crosshairs == 0 && imported.keys == 0) summary += loc::tr("settings updated");
    summary += ".";
    settingsNotice = std::move(summary);
    settingsNoticeAt = time;
}

void App::generalPage() {
    if (kit.side(loc::tr("IMPORT FROM VALORANT"))) kit.ask("import valorant");
    kit.sideText(loc::tr("Copies your sensitivity, crosshairs, key bindings and the other settings both games have from the VALORANT on this PC."));
    if (!settingsNotice.empty() && time - settingsNoticeAt < 10) kit.sideText(loc::diagnostic(settingsNotice));
    if (kit.confirm("import valorant", loc::tr("IMPORT FROM VALORANT"),
            loc::tr("Replaces your sensitivity, crosshairs, key bindings, hold or toggle, auto-equip, weapon hand, blood, tracers and enemy highlight color with those of the last VALORANT account used on this PC."),
            loc::tr("IMPORT")))
        importValorantSettings();
    kit.beginList("general", MenuKit::kTop);
    int language = static_cast<int>(settings.language);
    if (kit.dropdown(loc::tr("Language"), language, {loc::russian() ? "Системный" : "System", "English", "русский"})) {
        settings.language = static_cast<loc::Preference>(language);
        loc::apply(settings.language);
        if (!test.on && !saveSettings(settings, settingsFile))
            message("Could not save the settings.", "ValEngine", MB_ICONWARNING);
    }
    kit.section(loc::tr("ACCESSIBILITY"));
    kit.onOff(loc::tr("Show Enemy Highlight"), settings.outline);
    kit.inside(true);
    kit.enabled(settings.outline > 0);
    int color = int(settings.outlineColor);
    // in the order of BotHighlight
    if (kit.dropdown(loc::tr("Enemy Highlight Color"), color, {loc::tr("Red (Default)"), loc::tr("Purple (Tritanopia)"), loc::tr("Yellow (Deuteranopia)")})) settings.outlineColor = float(color);
    kit.enabled(true);
    kit.inside(false);

    kit.section(loc::tr("MOUSE"));
    kit.slider(loc::tr("Sensitivity: Aim"), settings.sens, .01f, 3, 3, loc::tr("The same number as in VALORANT. Click the box to write it."));
    kit.slider(loc::tr("Scoped Sensitivity Multiplier"), settings.scopeSens, .1f, 3, 3);
    kit.slider(loc::tr("ADS Sensitivity Multiplier"), settings.adsSens, .1f, 3, 3);

    kit.section(loc::tr("OTHER"));
    kit.pair(loc::tr("First Person Handedness"), settings.leftHanded, loc::tr("Right"), loc::tr("Left"), loc::tr("The hand that holds the weapons, the knife and the abilities."));

    kit.section(loc::tr("INTERFACE"));
    kit.onOff(loc::tr("Show HUD"), settings.showHud, loc::tr("Off: only the crosshair and the kill banner stay."));
    const auto& chatKey = settings.keys.t[ActChat];
    kit.onOff(loc::tr("Show Chat"), settings.showChat, (std::string(loc::tr("Off: no message comes up. ")) + loc::tr(keyName(chatKey[chatKey[0] ? 0 : 1])) + loc::tr(" still opens it.")).c_str());
    kit.onOff(loc::tr("Show Kill Banner"), settings.killBanner, loc::tr("Off: no kill sound either."));
    kit.inside(true);
    kit.enabled(settings.killBanner > 0);
    if (kit.onOff(loc::tr("Show Skull in the Default Banner"), settings.skull)) banner.skull(settings.skull > 0);
    kit.enabled(true);
    kit.inside(false);

    kit.section(loc::tr("EFFECTS"));
    kit.onOff(loc::tr("Show Blood"), settings.blood, loc::tr("Off: sparks."));
    kit.onOff(loc::tr("Show Bullet Tracers"), settings.tracers);
    kit.endList();
}

namespace {
    std::string localizedKey(int k) {
        const std::string name = keyName(k);
        if (loc::russian()) {
            if (name == "Left") return "Стрелка влево";
            if (name == "Right") return "Стрелка вправо";
            if (name == "Down") return "Стрелка вниз";
        }
        return loc::tr(name);
    }
}

void App::keyRow(Action a) {
    auto& slots = settings.keys.t[size_t(a)];
    const int box = kit.keys(a == ActLeft ? (loc::russian() ? "Влево" : "Left") : a == ActRight ? (loc::russian() ? "Вправо" : "Right") : loc::tr(kActionInfos[size_t(a)].name), localizedKey(slots[0]), localizedKey(slots[1]), ui.captureAction == a ? ui.captureSlot : -1);
    if (box < 0 || ui.captureAction >= 0) return;
    if (box >= 2) slots[size_t(box - 2)] = 0;
    else {
        ui.captureAction = a;
        ui.captureSlot = box;
        ui.captureReleased = false;
    }
}

void App::controlsPage() {
    kit.sideText(loc::tr("Click a box and press a key, a mouse button or the wheel. Esc cancels, and the right button clears it."));
    if (kit.side(loc::tr("RESET KEY BINDINGS"))) kit.ask("reset keys");
    if (kit.confirm("reset keys", loc::tr("RESET KEY BINDINGS"), loc::tr("Every key of the three pages goes back to the default."), loc::tr("RESET"))) settings.keys.standard();
    kit.subtabs({loc::tr("ACTIONS"), loc::tr("EQUIPMENT"), loc::tr("INTERFACE")}, subpage[ControlsPage]);
    kit.beginList("controls", MenuKit::kUnderSubtabs);
    switch (subpage[ControlsPage]) {
        case 0:
            kit.section(loc::tr("MOVEMENT"));
            for (const Action a : {ActForward, ActBack, ActLeft, ActRight}) keyRow(a);
            keyRow(ActWalk);
            kit.onOff(loc::tr("Toggle Walk"), settings.toggleWalk);
            keyRow(ActJump);
            keyRow(ActCrouch);
            kit.onOff(loc::tr("Toggle Crouch"), settings.toggleCrouch);
            kit.section(loc::tr("WORLD"));
            keyRow(ActUse);
            keyRow(ActSpike);
            kit.section(loc::tr("ABILITIES"));
            for (const Action a : {ActAbilityC, ActAbilityQ, ActAbilityE, ActUltimate}) keyRow(a);
            break;
        case 1:
            kit.section(loc::tr("WEAPONS"));
            for (const Action a : {ActFire, ActAim}) keyRow(a);
            kit.pair(loc::tr("Aim Down Sights"), settings.toggleAim, loc::tr("Hold"), loc::tr("Toggle"));
            kit.pair(loc::tr("Sniper Rifle Aim"), settings.toggleScope, loc::tr("Hold"), loc::tr("Toggle"));
            for (const Action a : {ActReload, ActInspect}) keyRow(a);
            kit.section(loc::russian() ? "ЭКИПИРОВКА" : "EQUIP");
            for (const Action a : {ActPrimary, ActSecondary, ActMelee, ActLastWeapon}) keyRow(a);
            kit.pair(loc::tr("Auto-Equip Prioritizes"), settings.autoEquip, loc::tr("Most Recent"), loc::tr("Strongest"), loc::tr("Which weapon comes back after an ability or the spike."));
            break;
        default:
            kit.section(loc::tr("INTERFACE"));
            for (const Action a : {ActShop, ActScoreboard, ActChat, ActRestart}) keyRow(a);
    }
    kit.endList();
}

// The window always covers the monitor: what changes is the size of what is drawn, stretched to it.
void App::resolutionRow() {
    struct Shape { int w, h; const char* name; };
    static constexpr Shape kKnown[]{
        {2560, 1440, "16:9"}, {1920, 1080, "16:9"}, {1760, 990, "16:9"}, {1600, 900, "16:9"}, {1366, 768, "16:9"}, {1280, 720, "16:9"},
        {2560, 1600, "16:10"}, {1920, 1200, "16:10"}, {1728, 1080, "16:10"}, {1680, 1050, "16:10"}, {1440, 900, "16:10"}, {1280, 800, "16:10"},
        {1920, 1440, "4:3"}, {1600, 1200, "4:3"}, {1440, 1080, "4:3"}, {1400, 1050, "4:3"}, {1280, 960, "4:3"}, {1152, 864, "4:3"}, {1024, 768, "4:3"},
        {1350, 1080, "5:4"}, {1280, 1024, "5:4"}};
    const int w = int(renderer.windowWidth()), h = int(renderer.windowHeight());
    std::vector<Shape> all{{0, 0, loc::tr("Monitor")}};
    for (const Shape& s : kKnown)
        if (s.w <= w && s.h <= h && (s.w != w || s.h != h)) all.push_back(s);
    std::vector<std::string> names;
    int current = 0;
    for (size_t k = 0; k < all.size(); k++) {
        names.push_back(std::to_string(k ? all[k].w : w) + " x " + std::to_string(k ? all[k].h : h) + " (" + all[k].name + ")");
        if (k && all[k].w == int(settings.resolutionWidth) && all[k].h == int(settings.resolutionHeight)) current = int(k);
    }
    if (!kit.dropdown(loc::tr("Resolution"), current, names, loc::tr("Always stretched to the whole monitor."))) return;
    settings.resolutionWidth = float(all[size_t(current)].w);
    settings.resolutionHeight = float(all[size_t(current)].h);
}

void App::videoPage() {
    const auto fps = [&](const char* name, float& v) {
        int n = int(v);
        if (kit.slider(name, n, 0, 500, nullptr, loc::tr("Unlimited"))) v = n > 0 && n < 30 ? 30.f : float(n);
    };
    kit.beginList("video", MenuKit::kTop);
    kit.section(loc::tr("DISPLAY"));
    resolutionRow();
    const bool changesShape = std::abs(renderer.screenWidth() * renderer.windowHeight() - renderer.windowWidth() * renderer.screenHeight())
        > .01f * renderer.windowWidth() * renderer.screenHeight();
    kit.inside(true);
    kit.enabled(changesShape);
    kit.onOff(loc::tr("True Stretched Resolution"), settings.trueStretch, changesShape
        ? loc::tr("On: the world and the bots are stretched too, and less is seen at the sides. Off: only the interface and the crosshair are.")
        : loc::tr("Choose a resolution with another shape, such as 4:3, to use it."));
    kit.enabled(true);
    kit.inside(false);
    int scale = int(settings.renderScale);
    if (kit.slider(loc::tr("Render Scale"), scale, 50, 200, loc::tr("Of the world only. Below 100: more FPS and less detail. Above it: smoother edges and fewer FPS."), nullptr, "%"))
        settings.renderScale = float(scale);
    kit.onOff(loc::tr("VSync"), settings.vsync, loc::tr("Synchronize frames with the monitor to avoid tearing. Lower game and menu FPS limits still apply."));
    kit.section(loc::tr("LIMIT FPS"));
    fps(loc::tr("Max FPS in Game"), settings.gameFps);
    fps(loc::tr("Max FPS in Menus"), settings.menuFps);
    kit.section(loc::tr("STATS"));
    kit.onOff(loc::tr("Show FPS and Speed"), settings.showInfo);
    kit.endList();
}

void App::audioPage() {
    kit.beginList("audio", MenuKit::kTop);
    kit.section(loc::tr("GAME"));
    const auto volume = [&](const char* name, float& v) {
        float hundred = v * 100;
        if (kit.slider(loc::tr(name), hundred, 0, 100, 0, nullptr, nullptr, "%")) v = hundred / 100;
    };
    volume("Master Volume", settings.volume);
    volume("Effects Volume", settings.effectsVolume);
    volume("UI Volume", settings.uiVolume);
    volume("Voice Volume", settings.voiceVolume);
    volume("Music Volume", settings.musicVolume);
    const AudioMix mix{test.on ? test.volume : settings.volume, settings.effectsVolume, settings.uiVolume, settings.voiceVolume};
    sound.setMix(mix);
    program.menuSound.setMix(mix);
    kit.onOff(loc::tr("Announcer and Agent Voices"), settings.narration);
    if (!hasSound) kit.note(loc::diagnostic(soundError));
    kit.section(loc::tr("RHYTHM"));
    volume("Hit Volume", settings.hitVolume);
    if (kit.settled()) hitSound(Judgement::Perfect);
    std::vector<std::string> sounds;
    for (int k = 0; k < HitSounds::count(); k++) sounds.push_back(loc::tr(HitSounds::name(k)));
    int which = int(settings.hitSound);
    if (kit.dropdown(loc::tr("Hit Sound"), which, sounds)) {
        settings.hitSound = float(which);
        hitSound(Judgement::Perfect);
    }
    kit.slider(loc::tr("Timing Offset"), settings.musicOffset, -300, 300, 0, loc::tr("Raise it if your perfect shots count as late."), nullptr, " ms");
    kit.endList();
}
