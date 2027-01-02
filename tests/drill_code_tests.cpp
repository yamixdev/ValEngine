#include "game/drills/drill_code.h"
#include "app/menu/play_layout.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
static int failures = 0;

static void verifies(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", name);
    failures += !ok;
}

static bool near(const Vec3& a, const Vec3& b) { return std::fabs(a.x - b.x) < .06f && std::fabs(a.y - b.y) < .06f && std::fabs(a.z - b.z) < .06f; }

static bool same(const DrillPlan& a, const DrillPlan& b) {
    bool r = a.title == b.title && a.site == b.site && a.map == b.map && near(a.start, b.start) && std::fabs(a.yaw - b.yaw) < .001f && a.defense == b.defense
        && a.still == b.still && a.seconds == b.seconds && a.few == b.few && a.many == b.many && a.spike.has_value() == b.spike.has_value() && a.spots.size() == b.spots.size();
    if (r && a.defense) r = a.atOnce == b.atOnce && std::fabs(a.gap - b.gap) < .01f;
    if (r && a.spike) r = near(a.spike->pos, b.spike->pos) && a.enemies == b.enemies && std::fabs(a.spike->seconds - b.spike->seconds) < .01f;
    for (size_t i = 0; r && i < a.spots.size(); i++) {
        const DrillSpot &s = a.spots[i], &q = b.spots[i];
        r = near(s.pos, q.pos) && std::fabs(s.yaw - q.yaw) < .001f && s.gun == q.gun && s.crouched == q.crouched && s.way == q.way
            && s.opens.has_value() == q.opens.has_value() && (!s.opens || near(*s.opens, *q.opens)) && s.path.size() == q.path.size();
        for (size_t k = 0; r && k < s.path.size(); k++) r = near(s.path[k], q.path[k]);
    }
    return r;
}

// With a folder, also checks every drill in it and prints their codes: drill_code_tests <folder>
int main(int argc, char** argv) {
    {
        // The narrowest selectable ratio, standard widescreen and ultrawide.
        for (const float width : {1350.f, 1440.f, 1728.f, 1920.f, 2560.f}) {
            const auto l = play_menu::layout(width);
            verifies("play map cards and launch controls stay within the page", l.mapCardWidth >= 150
                && l.stageX > l.side + l.maps && l.stageWidth >= 600 && l.launchWidth >= 180
                && l.stageX + l.stageWidth <= width - l.side + .01f);
            const auto actions = play_menu::drillActions(l.stageWidth, 130, 110);
            verifies("drill row reserves useful details and distinct share/start actions",
                actions.details >= 220 && actions.share >= 156 && actions.start >= 150
                && std::abs(actions.details + actions.share + actions.start - l.stageWidth) < .01f);
        }
        SavedDrill a, b;
        a.file = "a.drill";
        a.spots = 1;
        b.file = "b.drill";
        b.spots = 0;
        const std::vector<const SavedDrill*> current{&a, &b};
        verifies("row Start is disabled for an empty drill or a missing filename", play_menu::canStart(a) && !play_menu::canStart(b) && !play_menu::canStart(SavedDrill{}));
        verifies("select only a still-available playable drill", play_menu::selected(current, a.file) == &a
            && !play_menu::selected(current, b.file) && !play_menu::selected(current, "gone.drill")
            && !play_menu::selected(current, {}));
        verifies("changing map or side invalidates selection", !play_menu::selected({&b}, a.file));
        DrillPlan live;
        live.map = "Ascent";
        live.spots.emplace_back();
        verifies("stale files cannot open on another map or side", play_menu::canLaunch(live, "Ascent", false)
            && !play_menu::canLaunch(live, "Triad", false) && !play_menu::canLaunch(live, "Ascent", true));
        live.spots.clear();
        verifies("a drill emptied since last refresh cannot launch", !play_menu::canLaunch(live, "Ascent", false));
    }
    DrillPlan p;
    p.title = "Entrada pela Main \xC3\xA9 r\xC3\xA1pida";
    p.map = "Triad";
    p.site = "C";
    p.start = {-1350.123f, 7750.5f, 101};
    p.yaw = -3.1f;
    p.spike = SpikeSpot{{100, 200, 300}, 1, 30};
    for (int i = 0; i < DrillPlan::kMostSpots; i++) {
        DrillSpot s;
        s.pos = {float(i * 333 - 9000), float(9000 - i * 250), float(i * 7)};
        s.yaw = float(i) / 10 - 3;
        s.gun = i % 21 - 1;
        s.crouched = i % 3 == 0;
        s.way = OpenWay(i % kOpenWays);
        if (i % 2) s.opens = s.pos + Vec3{150.5f, -80, 0};
        p.spots.push_back(s);
    }
    DrillPlan d = p;
    d.defense = true;
    d.gap = .8f;
    for (DrillSpot& s : d.spots) {
        s.opens.reset();
        for (int k = 0; k < DrillPlan::kMostSteps; k++) s.path.push_back(s.pos + Vec3{k * 100.f, k * -60.f, 0});
    }
    DrillPlan q;
    std::string why;
    const std::string code = writeDrillCode(p);
    verifies("an attack comes back the same", readDrillCode(code, q, why) && same(p, q));
    verifies("   and gives the same code", writeDrillCode(q) == code);
    verifies("a defense comes back the same", readDrillCode(writeDrillCode(d), q, why) && same(d, q));
    DrillPlan calm = p;
    calm.spike.reset();
    calm.still = true;
    verifies("bots that stand still come back so", readDrillCode(writeDrillCode(calm), q, why) && same(calm, q));
    verifies("   and only their code needs the new version", writeDrillCode(calm).starts_with("VALDRILL2-") && code.starts_with("VALDRILL1-"));
    verifies("with a message around it", readDrillCode("look at this: " + code + "\nnice one", q, why) && same(p, q));
    verifies("with words right after it", readDrillCode(code + " nice one", q, why) && same(p, q));
    std::string broken = code;
    for (size_t at = 60; at < broken.size(); at += 61) broken.insert(at, "\r\n");
    verifies("broken in lines", readDrillCode(broken, q, why) && same(p, q));
    verifies("nothing a chat takes for bold or italic", code.find_first_of("_*~`|") == std::string::npos);

    const auto refused = [&](const std::string& text) {
        DrillPlan kept = d;
        why.clear();
        return !readDrillCode(text, kept, why) && !why.empty() && same(kept, d);
    };
    verifies("refuses what is not a code", refused("hello") && refused("") && refused("VALDRILL") && refused("VALDRILL1-"));
    verifies("refuses one of a newer version", refused("VALDRILL3-" + code.substr(10)) && why.find("newer") != std::string::npos);
    bool all = true;
    for (size_t n = 0; n < code.size(); n++) all &= refused(code.substr(0, n));
    verifies("refuses one cut anywhere", all);
    all = true;
    for (size_t n = 10; n < code.size(); n++) {
        std::string t = code;
        t[n] = t[n] == 'A' ? 'B' : 'A';
        // the spare bits of the last letter say nothing
        if (DrillPlan kept; readDrillCode(t, kept, why)) all &= same(kept, p);
    }
    verifies("a wrong letter never gives another drill", all);

    DrillPlan hostile = p;
    hostile.title = "two\nmap Other";
    hostile.map = "Triad";
    verifies("a title has a single line", readDrillCode(writeDrillCode(hostile), q, why) && q.title == "twomap Other");
    hostile.map = "..\\Triad";
    verifies("a map is only a name", refused(writeDrillCode(hostile)));

    using Names = std::vector<std::string>;
    verifies("the regions of each map", regionsOf("Ascent") == Names{"A", "B", "Mid"} && regionsOf("Triad") == Names{"A", "B", "C", "Mid"} && regionsOf("Jam") == Names{"A", "B", "C"}
        && regionsOf("Duality") == Names{"A", "B"} && regionsOf("Unknown") == Names{"A", "B", "C", "Mid"});
    const auto file = std::filesystem::temp_directory_path() / "val_drill_code_test.drill";
    const auto read = [&](const std::string& head) {
        std::ofstream(file, std::ios::trunc) << "drill 1\n" << head << "\nstart 0 0 0 0\n";
        q = {};
        return loadPlan(q, file);
    };
    verifies("an older file has its site in the title", read("title mid - Top to Market\nmap Ascent") && q.site == "Mid" && q.title == "Top to Market" && q.fullTitle() == "Mid - Top to Market");
    verifies("   and keeps what is not one", read("title C - Long\nmap Ascent") && q.site.empty() && q.title == "C - Long");
    verifies("a new one says it apart", read("title A - Long\nmap Ascent\nsite B") && q.site == "B" && q.title == "A - Long");
    verifies("   and none is others", read("title A - Long\nmap Ascent\nsite ") && q.site.empty() && q.title == "A - Long" && siteTitle(q.site) == "OTHERS");
    verifies("a site the map does not have is others", read("title Long\nmap Ascent\nsite C") && q.site.empty());
    verifies("saved and read again", savePlan(p, file) && loadPlan(q, file) && same(p, q) && writeDrillCode(q) == code);
    std::filesystem::remove(file);

    std::mt19937 dice(7);
    int taken = 0;
    for (int n = 0; n < 20000; n++) {
        std::string t = code;
        for (int k = 0; k < 3; k++) t[10 + dice() % (t.size() - 10)] = char('A' + dice() % 26);
        taken += readDrillCode(t, q, why) && !same(q, p);
    }
    verifies("none of 20000 broken codes passes", taken == 0);

    if (argc > 1)
        for (const auto& f : std::filesystem::directory_iterator(argv[1])) {
            const bool ok = loadPlan(p, f.path()) && readDrillCode(writeDrillCode(p), q, why) && same(p, q);
            failures += !ok;
            std::printf("%s %-36s %-7s %-34s %s\n", ok ? "ok   " : "FAIL", f.path().filename().string().c_str(), siteTitle(p.site).c_str(), p.title.c_str(), writeDrillCode(p).c_str());
        }
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
