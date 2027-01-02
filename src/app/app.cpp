#include "app/app.h"
#include "game/modes/ranks.h"
#include "game/ui/language.h"
#include "app/hud_style.h"
#include "app/locale.h"
#include "app/locale_diagnostic.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <random>
#include <cctype>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <psapi.h>
#include <timeapi.h>

static GameReader& extractorOf(Program& p, const std::filesystem::path& data) {
    if (!p.extractor) p.extractor = std::make_unique<GameReader>(data, L"extraction.log");
    return *p.extractor;
}

static Refresher& refresherOf(Program& p, const std::filesystem::path& data) {
    if (!p.refresher) p.refresher = std::make_unique<Refresher>(data);
    return *p.refresher;
}

static MapReads& mapReadsOf(Program& p, const std::filesystem::path& data) {
    if (!p.mapReads) p.mapReads = std::make_unique<MapReads>(data);
    return *p.mapReads;
}

App::App(Options o, Program& p)
    : options(std::move(o)), test(options.test), program(p), renderer(p.renderer),
      dataFolder(options.preview ? (test.on ? test.folder : options.exe.parent_path()) / L"preview" : std::filesystem::path(options.map).parent_path()),
      reader(dataFolder), skinTextReader(dataFolder, L"skin-text.log"), extractor(extractorOf(p, dataFolder)),
      extraction(p.extraction), extracting(p.extracting), refresher(refresherOf(p, dataFolder)), mapReads(mapReadsOf(p, dataFolder)),
      knifeReader(dataFolder, L"knife.log"),
      impactsFile(dataFolder / L"Impacts.fx"), impactsReader(dataFolder, L"impacts.log"), spikeFile(dataFolder / L"Spike.spike"), spikeReader(dataFolder, L"spike.log"),
      abilitiesReader(dataFolder, L"abilities.log"),
      surfacesFolder(dataFolder / L"surfaces"), surfacesReader(dataFolder, L"surfaces.log"),
      narrator(dataFolder / L"voices"), voicesReader(dataFolder, L"voices.log"),
      skyReader(dataFolder, L"sky.log"),
      statsFile(dataFolder / L"WeaponStats.txt"), statsReader(dataFolder, L"stats.log"), bannersFolder(dataFolder / L"banners"),
      bannerReader(dataFolder, L"banners.log"), hudFile(dataFolder / L"Game.hud"), hudReader(dataFolder, L"hud.log"),
      handsFolder(dataFolder / L"hands"), handsReader(dataFolder, L"hands.log"),
      agentsReader(dataFolder, L"agents.log") {}

void App::message(const std::string& text, const char* title, UINT icon) const {
    if (!test.on) MessageBoxW(window, loc::wide(loc::diagnostic(text)).c_str(), loc::wide(loc::tr(title)).c_str(), icon);
}

void App::selectLanguage() {
    loc::apply(settings.language);
    if (!hud::canDisplay(settings.language)) setLanguage(Language::English);
}

int App::run(HINSTANCE instance) {
    const double asked = now();
    if (test.on) {
        ui.unattended = true;
        // a crash ends the test instead of opening a Windows dialog; and whoever is using the computer comes first
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    }
    if (options.preview) {
        std::error_code e;
        std::filesystem::create_directories(dataFolder, e);
    }
    settingsFile = (options.preview ? dataFolder : options.exe.parent_path()) / L"settings.ini";
    if (!test.on) loadSettings(settings, settingsFile);
    else {
        settings.language = languageFor(test.language);  // reproducible screenshots and logs
        settings.gameFps = settings.menuFps = test.fps;
        settings.resolutionWidth = test.resolution[0];
        settings.resolutionHeight = test.resolution[1];
        settings.renderScale = test.renderScale;
        settings.trueStretch = test.trueStretch;
    }
    if (test.on) settingsFile = test.folder / "settings.ini";  // never the one of whoever is using the computer
    settingsKept = settingsText(settings);
    selectLanguage();
    keepShaders(dataFolder / L"shaders");
    if (!openWindow(instance)) return 1;
    showScreen();
    if (isCurrent(hudFile, HudArt::kVersion)) loadHud();
    buildLevel(level, options.map);
    if (options.preview) {
        level.name = L"ValEngine";
        page = GeneralPage;
        ui.menuOpen = true;
    }
    mapReads.enter(level.name);
    if (!setup()) {
        close();
        return 0;
    }
    if (!gameHud.art.ready() && isCurrent(hudFile, HudArt::kVersion)) loadHud();
    hasSound = sound.init(soundError);
    // Publish the loading screen's metadata and clear color before either worker starts.
    prepareLoadingPicture();
    const Vec3 sky = level.skyColor.value_or(Vec3{.45f, .6f, .78f});
    renderer.sky[0] = sky.x;
    renderer.sky[1] = sky.y;
    renderer.sky[2] = sky.z;
    bool isOpen = false;
    std::string mapError;
    whileLoading({[&] { isOpen = loadLevel(mapError); }, [&] { startGear(); }});
    // Both jobs have been joined; only this thread owns the immediate context.
    if (ui.quit) {
        close();
        return 0;
    }
    if (!mapError.empty()) message(mapError, "Map not loaded", MB_ICONERROR);
    for (const auto& [error, title] : loadingWarnings) message(error, title.c_str(), MB_ICONWARNING);
    if (!isOpen) {
        close();
        return 1;
    }
    // Hands were read in the background. Receiving them can publish HUD data, so do it here.
    if (handsLoad.valid()) pollHands();
    if (!startRhythm()) {
        close();
        return 1;
    }
    placeParts();
    mode = makeGameMode(level);
    kit.say = [this](MenuKit::Cue cue) { say(cue); };
    pictures.init(renderer.dev(), dataFolder / L"icons");
    if (rhythm || level.isMenu) ui.menuOpen = true;  // to pick a song, or where to go
    backToStart();
    if (!level.isMenu) startBots();
    if (test.on) testSettings();
    restartBots();
    startReaders();
    connectCombat();
    hands = !test.on || !test.keys.empty() || test.mouse || test.mouseDown;
    startClock();
    startChat();
    startMods();
    if (test.on && !test.drill.empty()) {
        const auto file = drillsFolder() / (test.drill + ".drill");
        placeCamera();
        if (test.editor) editDrill(file);
        else if (DrillPlan plan; loadPlan(plan, file)) playDrill(file, plan);
        startClock();
    }
    if (!options.drill.empty() && level.hasMap) {
        placeCamera();
        if (options.plan) playDrill(options.drill, *options.plan);
        else if (DrillPlan plan; loadPlan(plan, options.drill)) playDrill(options.drill, plan);
        startClock();
    }
    if ((options.deathmatch || test.deathmatch > 0) && level.hasMap) {
        placeCamera();
        if (test.deathmatch > 0) settings.deathmatchGoal = float(test.deathmatch), settings.botsEnabled = 1;
        if (test.deathmatchRank >= 0) settings.botsRank = float(std::min(test.deathmatchRank, int(kRanks.size()) - 1));
        playDeathmatch();
        startClock();
    }
    measures.openingMs = (now() - asked) * 1000;
    bool chineseInput = inChinese();
    while (!ui.quit) {
        const Language language = settings.language;
        if (!frame()) break;
        if (language != settings.language) {
            // Rebuild between frames, when the atlas is unlocked. Keep the loaded HUD pack.
            selectLanguage();
            ImGui::GetIO().Fonts->Clear();  // the picture too: over the old letters, the new ones get specks
            hud::loadFonts();
            if (gameHud.art.ready()) gameHud.art.loadFonts();
            chineseInput = inChinese();
        }
        // In English only the search field needs Chinese glyphs, and only after Han input.
        if (!chineseInput && filter[0] && gameHud.art.ready()
            && std::string_view(filter).find_first_of("\xe3\xe4\xe5\xe6\xe7\xe8\xe9") != std::string_view::npos) {
            hud::mergeChinese(32, false, gameHud.art.font(HudArt::Regular));
            chineseInput = true;
        }
    }
    close();
    return 0;
}

bool App::openWindow(HINSTANCE instance) {
    timeBeginPeriod(1);
    const bool isFirst = !program.window;
    if (isFirst) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ui.renderer = &renderer;
        window = program.window = createWindow(instance, test.on ? test.fullscreen : !options.preview);
        if (!window || !renderer.init(window)) {
            message(renderer.error(), "Video error", MB_ICONERROR);
            return false;
        }
        const RAWINPUTDEVICE rd{1, 2, 0, window};
        RegisterRawInputDevices(&rd, 1, sizeof rd);
    } else {
        window = program.window;
        ui.quit = ui.menuOpen = ui.shopOpen = ui.holdsEscape = false;
        ui.captureAction = -1;
        Weapon::match = {};
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    dpi = float(GetDpiForWindow(window)) / 96;
    MenuKit::style(dpi);
    hud::loadFonts();
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(renderer.dev(), renderer.ctx());
    if (ui.unattended) {
        static std::string ours;  // the one of the computer stays as it is
        ours = test.clipboard;
        ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) { ours = text; };
        ImGui::GetPlatformIO().Platform_GetClipboardTextFn = [](ImGuiContext*) { return ours.c_str(); };
    }
    ui.ready = true;
    if (isFirst && (!test.on || test.visible)) ShowWindow(window, test.on ? SW_SHOWNOACTIVATE : SW_SHOW);
    if (isFirst && !test.on) SetForegroundWindow(window);
    return true;
}

// Not in the thread of the window: nothing here can draw or use the interface.
bool App::loadLevel(std::string& mapError) {
    if (level.sign) {
        std::string e;
        if (!sign.init(renderer.dev(), level.sign->text, level.sign->center, level.sign->width, level.sign->relief, e) && test.on)
            std::ofstream(test.folder / L"sign.txt") << e;
    }
    if (std::string e; !level.glass.empty() && !glass.init(renderer.dev(), level.glass, e) && test.on)
        std::ofstream(test.folder / L"glass.txt") << e;
    if (level.isBackdrop) openBackdrop();
    else if (!level.file.empty()) {
        const Vec3 fallbackSun = level.map.sun;
        const bool isRead = loadLevelFile(level, mapError);
        if (isRead) mods.bridge.pointsOf.objects.take(level.map);
        loadingDone.fetch_add(.4f, std::memory_order_relaxed);
        if (!isRead || !scene.init(renderer.dev(), level.map, mapError, &level.air)) {
            discardFailedMap(fallbackSun);
            if (test.on) {
                std::ofstream(test.folder / L"measurement.txt") << "ERROR " << mapError << '\n';
                return false;
            }
        }
        // The device and map collision already own everything they need. Release draw data
        // before taking the (independent) navigation snapshot, so their peaks do not overlap.
        dropDrawnMap();
        if (level.hasMap) {
            startFromMap(level);
            ambience.open(std::filesystem::path(level.file).replace_extension(L".amb").wstring());
            findWays();
            parts.init(level.map);
            portals.init(level.map);
            mapUse.init(&level.map, &parts);
            bots.uses = &mapUse;
        }
    }
    if (test.hasPosition) {
        level.start.pos = test.position;
        level.startYaw = test.yaw;
    }
    return true;
}

// The weapons, the hands and the bots.
void App::startGear() {
    startWeapons();
    startKnife();
    startHands();
    loadingDone.fetch_add(.15f, std::memory_order_relaxed);
    if (hasWeapons && isCurrent(impactsFile, "TRIA")) impactsRead = impacts.init(renderer, impactsFile.wstring(), impactsError);
    if (!level.isMenu) readBots();
    loadingDone.fetch_add(.2f, std::memory_order_relaxed);
}

// The songs use the interface, which belongs to the thread of the window.
bool App::startRhythm() {
    if (!level.screen) return true;
    std::string e;
    rhythm = std::make_unique<RhythmStage>();
    if (!rhythm->init(renderer, *level.screen, dataFolder.parent_path() / L"beatmaps", window, e)) {
        message(e, "Rhythm mode not loaded", MB_ICONERROR);
        return false;
    }
    if (!test.song.empty()) rhythm->openForTest(test.song, test.songFrom, test.menu && test.editor, test.newSong);
    return true;
}

// Walking the whole map takes a moment: it goes on behind, over a copy, since the pieces of the map move meanwhile. In it every door is open
// and nothing that breaks is there: who gets to one opens it or breaks it (MapUse).
void App::findWays() {
    World world = level.world();
    for (size_t k = 0; k < level.map.parts.size(); k++) {
        const PartCpu& p = level.map.parts[k];
        world.movePart(int(k), p.opens, p.turns != 0 || (dot(p.opens, p.opens) <= 0 && p.life > 0));
    }
    ways = std::async(std::launch::async, [world = std::move(world), start = level.start.pos, aids = WayAids{level.map.portals, level.map.ropes}]() mutable
        -> std::shared_ptr<const Ways> {
        auto r = std::make_shared<Ways>();
        World snapshot = std::move(world);
        r->find(snapshot, {start}, aids);
        return r;
    }).share();
}

// What the scene already has does not stay in memory twice.
void App::dropDrawnMap() {
    auto& points = mods.bridge.pointsOf;
    points.objects.read = [this](int piece) { return scene.corners(renderer.ctx(), piece); };
    points.newMap();
    level.map.dropDrawData();
}

// Do not retain partial collision, fall zones, device objects or meshes from a failed attempt.
// This also gives a later backdrop retry a fresh scene. No map part or nav task refers to a failed map.
void App::discardFailedMap(Vec3 fallbackSun) {
    level.hasMap = false;
    level.map = MapCpu{};
    level.map.sun = fallbackSun;
    level.air = AirLight{};
    scene = Scene{};
    mods.bridge.pointsOf.objects.take(level.map);
}

// The place works without its sky, which is read from the game in the background the first time.
void App::openBackdrop() {
    const Vec3 fallbackSun = level.map.sun;
    std::string error;
    const bool isRead = loadLevelFile(level, error);
    if (isRead) mods.bridge.pointsOf.objects.take(level.map);
    if (!isRead || !scene.init(renderer.dev(), level.map, error, &level.air)) {
        discardFailedMap(fallbackSun);
        if (!skyRead) readingSky = skyReader.init({"sky", textOf(level.file)});
    }
    dropDrawnMap();
}

void App::startClock() {
    time = previousTime = startTime = infoAt = now();
    previousHand = hand;
    lastHand = hand == 0 ? 1 : 0;  // A saved loadout can start with the sidearm.
}

void App::advanceClock() {
    // Scenario time preserves fixed-step replay and the existing simulation clamp.
    time = test.fixedStep > 0 ? previousTime + test.fixedStep : now();
    frameGap = time - previousTime;
    dt = float(std::min(frameGap, 0.1));
    previousTime = time;
    measures.frames++;
    currentTiming.warmed = elapsed() > 1;
    currentTiming.simMs = dt * 1000.0;
}

void App::receiveGpu(const GpuSample& sample) {
    gpuWindow.add(sample);
    if (test.on) testGpu.push_back(sample);
}

void App::updateFrameStats(double limiterMs) {
    const double currentStart = now();
    if (const auto sample = completedInterval(currentTiming, frameStart, currentStart, limiterMs)) {
        timingWindow.push_back(*sample);
        if (test.on) testFrames.push_back(*sample);
    }
    frameStart = currentStart;
    currentTiming = {};
    currentTiming.id = ++frameId;
    for (const auto& sample : gpuTimer.poll(renderer.ctx(), frameId)) receiveGpu(sample);
    if (frameStart - infoAt < .5) return;
    const auto stats = frameDistribution(timingWindow);
    averageFps = stats.fps();
    worstFps = stats.lowFps();
    double game = 0, render = 0;
    for (const auto& frame : timingWindow) {
        game += frame.gameMs + frame.uiMs;
        render += frame.renderMs;
    }
    cost = {};
    if (!timingWindow.empty()) {
        cost.game = game / timingWindow.size();
        cost.render = render / timingWindow.size();
    }
    cost.gpu = gpuWindow.average();
    gpuWindow = {};
    PROCESS_MEMORY_COUNTERS memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory)) memoryMb = float(memory.WorkingSetSize) / (1024 * 1024);
    timingWindow.clear();
    infoAt = frameStart;
}

void App::showScreen() {
    UINT w = UINT(settings.resolutionWidth), h = UINT(settings.resolutionHeight);
    // chosen on a larger monitor
    if (float(w) > renderer.windowWidth() || float(h) > renderer.windowHeight()) w = h = 0;
    renderer.show(w, h, settings.renderScale / 100, settings.trueStretch > 0);
}

void App::beginInterface() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {renderer.screenWidth(), renderer.screenHeight()};
    dpi = float(GetDpiForWindow(window)) / 96 * renderer.screenHeight() / renderer.windowHeight();
    ImGui::GetStyle().FontScaleDpi = dpi;
    // Windows only says where the mouse is when it moves; ImGui asks by itself the rest of the time, and thinks of the window
    POINT p;
    if (renderer.isStretched() && !ui.unattended && GetForegroundWindow() == window && GetCursorPos(&p) && ScreenToClient(window, &p))
        io.AddMousePosEvent(float(p.x) * renderer.screenWidth() / renderer.windowWidth(), float(p.y) * renderer.screenHeight() / renderer.windowHeight());
}

bool App::frame() {
    // The deadline already includes the time spent in Present on the preceding frame.
    const double beforeLimiter = now();
    limiter.waitFor(ui.menuOpen ? settings.menuFps : settings.gameFps);
    updateFrameStats((now() - beforeLimiter) * 1000);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (test.on) {
        ui.menuOpen = test.menu;
        ui.shopOpen = test.shop;
    }
    // the main menu never closes: Esc goes back to its first page
    if (level.isMenu && !ui.menuOpen) {
        ui.menuOpen = true;
        page = MatchPage;
    }
    showScreen();
    advanceClock();
    pollReaders();
    if (!options.preview) pollUpdater();
    pollSpike();
    pollAbilities();
    pollWeapons();
    // in a drill, the end of the round is what brings the player back
    if (Deathmatch* d = playing() ? deathmatch() : nullptr) {
        if (d->over()) restartDrill(), d->skipCountdown();
        else if (d->mayReturn()) returnToMatch();
    } else if (playing() && (drill ? drill->over() : life <= 0 && test.dieAt <= 0 && time - diedAt > mode->respawnDelay())) respawn();
    alive = life > 0;
    // The menus change what is open during the frame; the decisions of this frame use what was open at its start.
    const bool isPlaying = playing();
    readKeys();
    drillKeys();
    if (rhythm) {
        rhythm->update(dt, isPlaying && !ui.shopOpen, musicGain(test.on ? test.volume : settings.volume, settings.musicVolume), settings);
        if (isPlaying && !ui.shopOpen && clicked[ActReload]) rhythm->restart();
        if (isPlaying && !ui.shopOpen && rhythm->isCounting()) countdown.update(sound, rhythm->wait());
        else countdown.reset();
        // Esc in the editor goes back to the menu, not to the game
        if (rhythm->isEditing() && !ui.menuOpen) {
            rhythm->closeEditor();
            ui.menuOpen = true;
        }
    }
    if (drill) {
        if (isPlaying) {
            if (clicked[ActRestart]) restartDrill();
            roundSounds();
            countdown.update(sound, drill->wait());
        } else countdown.reset();
    }
    if (isPlaying && !editor && !(drill && drill->wait() > 0)) matchTime += dt;
    // the game goes on behind the buy menu, as in a round of the game, and the player walks with it open
    if (editor) isPlaying ? editorFrame() : editor->release();
    else if (isPlaying) simulate();
    else jumpRequested = false;
    placeCamera();
    if (isPlaying && !editor) updateWeapons();
    else triggerReleased = false;  // the click on "Resume" does not become a shot
    if (isPlaying) stepDeathmatch();
    seeSpike(isPlaying && drill && drill->wait() <= 0);
    if (rhythm) rhythmKills();
    if (drill) drillKills();
    if (isPlaying && (drill || !ui.shopOpen)) narrate();
    if (test.on) testSequence();
    updateChat();
    followParts();
    ambience.update(sound, hasSound && level.hasMap && !level.isBackdrop && !level.isMenu && !editor, camera.eye,
        [this](const Vec3& from) { return directionOf(from, camera.eye).right; }, time, dt);
    sound.mono(settings.mono());
    sound.hrtf(settings.usesHrtf());
    if (test.on) testHear();
    sound.listen(editor ? editor->eye : camera.eye, yaw, pitch);
    sound.update({!test.hear.empty() ? 1.f : test.on ? test.volume : settings.volume, settings.effectsVolume, settings.uiVolume, settings.voiceVolume});
    menuSounds();
    if (test.on) testSound();

    const double uiStart = now();
    pictures.beginFrame(ui.menuOpen);
    beginInterface();
    if (test.on) testClicks();
    ImGui::NewFrame();
    if (!level.isMenu && !ui.menuOpen) drawHud();
    if (!chatShows() && !ui.menuOpen) drawReading();  // the chat says it too
    if (ui.shopOpen && !ui.menuOpen && hasWeapons) drawShop();
    if (rhythm && rhythm->isEditing()) {
        if (rhythm->drawEditor(renderer, kit, settings)) ui.menuOpen = false;
    } else if (ui.menuOpen) drawMenu();
    keepSettings();
    ui.holdsEscape = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || ImGui::GetIO().WantTextInput;
    leaveLoading();
    if (rhythm) rhythm->buildCanvas();
    ImGui::Render();
    const double drawStart = now();
    if (const auto missed = gpuTimer.begin(renderer.dev(), renderer.ctx(), frameId, currentTiming.warmed)) receiveGpu(*missed);
    renderWorld(isPlaying);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    renderer.toWindow();  // include the final stretch blit in the render sample
    gpuTimer.end(renderer.ctx());
    measures.drawMs = (now() - drawStart) * 1000;
    currentTiming.gameMs = (uiStart - frameStart) * 1000;
    currentTiming.uiMs = (drawStart - uiStart) * 1000;
    currentTiming.renderMs = measures.drawMs;
    if (test.on) {
        testMatch();
        testStrip();
        testTour();
        testFinish();
    }
    const double presentStart = now();
    const bool presented = renderer.present(settings.vsync > 0, false);
    currentTiming.presentMs = (now() - presentStart) * 1000;
    if (presented) return true;
    message(renderer.error(), "Video error", MB_ICONERROR);
    return false;
}

// What is chosen in the menus is kept at once, and not only on the way out: whatever ends the game later does not take it back.
void App::keepSettings() {
    if (time < settingsAt) return;
    const bool wasOpen = std::exchange(settingsOpen, ui.menuOpen);
    if (!ui.menuOpen && !wasOpen) return;
    settingsAt = time + 1;
    std::string text = settingsText(settings);
    if (text != settingsKept && saveSettings(settings, settingsFile)) settingsKept = std::move(text);
}

void App::close() {
    if (ui.ready) chatMatch();
    sound.muteAll();
    closeMods();
    if (!ui.unattended) ClipCursor(nullptr);
    const bool saved = test.on || saveSettings(settings, settingsFile);
    if (!saved) message("Could not save the settings.", "ValEngine", MB_ICONWARNING);
    ui.ready = false;
    rhythm.reset();  // its canvas uses the interface
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    timeEndPeriod(1);
}
