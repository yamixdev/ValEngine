#include "app/app.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void write(const fs::path& file, const char* content) {
    std::ofstream out(file, std::ios::binary);
    out << content;
    require(bool(out), "could not write synthetic fixture");
}
std::vector<std::string> commands(const fs::path& root) {
    std::vector<std::string> result;
    std::ifstream in(root / L"commands.txt");
    for (std::string line; std::getline(in, line);) result.push_back(line);
    return result;
}
struct Temp {
    fs::path path;
    Temp() {
        static unsigned sequence = 0;
        path = fs::temp_directory_path() / (L"valengine-loadout-fixture-" + std::to_wstring(GetCurrentProcessId())
            + L"-" + std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++sequence));
        require(fs::create_directory(path), "could not create isolated loadout fixture");
        fs::create_directory(path / L"skins");
        write(path / L"fixture-mode.txt", "current");
        write(path / L"Ghost.skins", "Fixture A\tA\tLevelA\nFixture B\tB\tLevelB\n");
    }
    ~Temp() {
        std::error_code e;
        if (!path.empty() && fs::exists(path / L"fixture-mode.txt", e)) fs::remove_all(path, e);
    }
};
}

struct LoadoutIntegrationTest {
    struct Fixture {
        Temp temp;
        std::unique_ptr<Program> program = std::make_unique<Program>();
        std::unique_ptr<App> app;
        Fixture() {
            Options o;
            o.map = (temp.path / L"fixture.map").wstring();
            o.test.on = o.test.refresh = true;
            app = std::make_unique<App>(std::move(o), *program);
            require(app->reader.available(), "isolated fake reader was not found");
            require(app->wantedWeapon != "Ghost", "Ghost must be an offhand test weapon");
        }
        fs::path skin(const wchar_t* name = L"A.weapon") const { return temp.path / L"skins" / name; }
        void base() { write(temp.path / L"Ghost.weapon", "TRAm"); }
        void validSkin(const wchar_t* name = L"A.weapon", bool old = false) {
            const auto file = skin(name);
            write(file, "TRAt");
            write(fs::path(file.wstring() + L".version"), old ? "1" : "999999");
        }
        void mode(const char* value) { write(temp.path / L"fixture-mode.txt", value); }
        void run() {
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (app->request.reading && std::chrono::steady_clock::now() < end) {
                app->time += .2;
                app->pollReaders();
                if (app->request.reading) std::this_thread::sleep_for(10ms);
            }
            require(!app->request.reading, "foreground reader did not finish");
            require(app->reader.check() == -1, "an untracked reader was left running");
        }
        void expectCommands(std::vector<std::string> expected) {
            require(commands(temp.path) == expected, "unexpected foreground reader commands");
        }
        void expectEquipped() {
            require(app->skinInUse["Ghost"] == "A", "skin was not selected after foreground read");
        }
    };
    static void seed(Weapon& w, const std::string& name, const std::wstring& skin = L"") {
        auto item = std::make_shared<Weapon::Item>();
        item->name = name;
        item->skin = skin;
        w.stored_.push_back(item);
    }
    static void seedCaches(Fixture& f) {
        for (auto* w : {&f.app->weapon, &f.app->knife, &f.app->showcase.weapon}) {
            seed(*w, "Ghost", f.skin().wstring());
            seed(*w, "Unrelated");
        }
        f.app->showcase.key = "Ghost|A";
    }
    static void expectCaches(Fixture& f, bool kept) {
        for (auto* w : {&f.app->weapon, &f.app->knife, &f.app->showcase.weapon}) {
            require(w->stored_.size() == (kept ? 2u : 1u), "cache did not invalidate just the changed weapon");
            require(w->stored_.back()->name == "Unrelated", "unrelated weapon cache was lost");
        }
        require(kept ? f.app->showcase.key == "Ghost|A" : f.app->showcase.key.empty(),
            "showcase key not updated on reader result");
    }
    static void baseAndSkin(bool existing) {
        Fixture f;
        if (existing) f.validSkin(L"A.weapon", true);
        f.app->use("Ghost", "A", false);
        require(f.app->request.reading, "missing base must start a read");
        f.run();
        f.expectCommands({"weapons", "skin"});
        f.expectEquipped();
        require(App::isCurrent(f.temp.path / L"Ghost.weapon") && App::isCurrent(f.skin(), "TRAt"),
            "two-stage read did not publish both files");
    }
    static void olderReader() {
        Fixture f;
        f.base();
        f.validSkin(L"A.weapon", true);
        f.mode("old");
        seedCaches(f);
        f.app->use("Ghost", "A", false);
        f.run();
        f.expectCommands({"skin"});
        f.expectEquipped();
        expectCaches(f, false);
        require(f.app->refresher.wasTried("skins/A.weapon"), "successful old-version reader was not remembered");
    }
    static void noOutput(bool missingBase) {
        Fixture f;
        if (!missingBase) f.base();
        f.mode("no-output");
        f.app->use("Ghost", "A", false);
        f.run();
        f.expectCommands({missingBase ? "weapons" : "skin"});
        require(!f.app->weaponNotice.empty(), "missing output should report an error");
        require(f.app->skinInUse["Ghost"].empty(), "missing output cannot equip a skin");
    }
    static void failedRefresh() {
        Fixture f;
        f.base();
        f.validSkin(L"A.weapon", true);
        f.mode("fail");
        seedCaches(f);
        f.app->use("Ghost", "A", false);
        f.run();
        f.expectCommands({"skin"});
        f.expectEquipped();
        expectCaches(f, true);
        require(!f.app->weaponNotice.empty(), "failed reread should explain retained skin");
    }
    static void rolls() {
        Fixture f;
        f.base();
        f.validSkin();
        f.validSkin(L"B.weapon");
        f.validSkin(L"A~1.weapon");
        auto& a = *f.app;
        a.skinInUse["Ghost"] = "A";
        a.born["Ghost"] = {"A", 17, 91};
        const auto retainsOldRoll = [&] {
            auto i = a.born.find("Ghost");
            return i != a.born.end() && i->second.color == "A" && i->second.grip == 17 && i->second.side == 91;
        };
        // Same color selection on a stowed weapon must not reroll.
        a.use("Ghost", "A", false);
        require(retainsOldRoll(), "same offhand skin selection discarded the roll");

        // For a slot swap, seed matching items then drain the actual ask's cache-hit future.
        // No real Weapon::read or D3D access is needed (the dummy Item has no GPU resources).
        write(f.temp.path / L"Vandal.weapon", "TRAm");
        seed(a.weapon, "Ghost", f.skin(L"A~1.weapon").wstring());
        seed(a.weapon, "Vandal");
        a.use("Ghost", "A", true);
        require(a.weapon.requestedSkin_ == f.skin(L"A~1.weapon").wstring() && a.weapon.requestedSide_ == 91,
            "equipping the same skin lost its grip or side");
        require(a.weapon.reading_.get()->name == "Ghost", "Ghost did not use seeded cache");
        a.use("Vandal", "", true);
        require(a.weapon.reading_.get()->name == "Vandal", "Vandal did not use seeded cache");
        a.use("Ghost", "A", true);
        require(a.weapon.reading_.get()->name == "Ghost", "Ghost did not use seeded cache on return");
        require(retainsOldRoll() && a.weapon.requestedSide_ == 91, "slot swap rerolled the same weapon");
        a.use("Vandal", "", true);
        (void)a.weapon.reading_.get();

        a.use("Ghost", "", false);
        a.use("Ghost", "A", false);
        require(!retainsOldRoll(), "standard-to-same-skin restored obsolete roll");
        a.born["Ghost"] = {"A", 17, 91};
        a.use("Ghost", "B", false);
        a.use("Ghost", "A", false);
        require(!retainsOldRoll(), "offhand A-to-B-to-A restored obsolete roll");
        a.born["Ghost"] = {"A", 17, 91};
        a.deleteAllSkins();
        require(a.born.empty(), "deleting all skins retained obsolete rolls");
        f.expectCommands({});
    }
};

int main() {
    wchar_t exe[32768];
    const auto length = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    require(length && length < std::size(exe), "cannot locate isolated fixture executable");
    const auto fixture = fs::path(exe).parent_path();
    require(fixture.parent_path().filename() == L"loadout-fixture" && fs::is_regular_file(fixture / L"extractor" / L"extractor.exe"),
        "refusing to run without the dedicated adjacent fake reader");
    int failures = 0;
    const auto run = [&](const char* name, auto test) {
        try {
            test();
            std::cout << name << ": passed\n";
        } catch (const std::exception& e) {
            ++failures;
            std::cerr << name << ": " << e.what() << '\n';
        }
    };
    run("missing base + existing old skin", [] { LoadoutIntegrationTest::baseAndSkin(true); });
    run("missing base + missing skin", [] { LoadoutIntegrationTest::baseAndSkin(false); });
    run("old reader success and cache reload", LoadoutIntegrationTest::olderReader);
    run("reader success without base", [] { LoadoutIntegrationTest::noOutput(true); });
    run("reader success without skin", [] { LoadoutIntegrationTest::noOutput(false); });
    run("failed refresh preserves cache", LoadoutIntegrationTest::failedRefresh);
    run("piece rolls across skin changes", LoadoutIntegrationTest::rolls);
    return failures ? 1 : 0;
}
