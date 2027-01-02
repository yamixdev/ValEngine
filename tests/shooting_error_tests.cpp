// The history and scale of the shooting error graph.
#include "game/ui/shooting_error.h"
#include "game/settings/settings.h"
#include <cmath>
#include <cstdio>

static int failures = 0;

static void verifies(const char* n, bool ok) {
    std::printf("%s %s\n", ok ? "ok   " : "FAIL", n);
    failures += !ok;
}

static bool nearby(float a, float b, float e = 1e-4f) { return std::fabs(a - b) < e; }

int main() {
    ShootingErrorGraph g;
    verifies("empty graph has the least scale", g.empty() && nearby(g.scale(), ShootingErrorGraph::kMinScale));
    g.add(.25f, 0);
    verifies("one shot holds firing error and no movement error", g.shots().size() == 1 && nearby(g.shots()[0].total(), .25f)
        && nearby(g.shots()[0].age, 0));
    verifies("scale covers a single first shot", nearby(g.scale(), .25f));
    g.add(1.2f, .6f);
    verifies("stacked shot and peak", nearby(g.peak(), 1.8f) && nearby(g.scale(), 1.8f));
    g.add(10, .25f);
    verifies("the scale is the peak itself", nearby(g.scale(), 10.25f));
    g.add(50, 50);
    verifies("scale stops at the largest scale", nearby(g.scale(), ShootingErrorGraph::kMaxScale));

    ShootingErrorGraph q;
    q.add(3.1f, 1.25f);
    verifies("the numbers are of the shot that just left", nearby(q.current().firing, 3.1f) && nearby(q.current().movement, 1.25f));
    q.advance(.2f);
    verifies("and go back to zero between shots", nearby(q.current().total(), 0) && nearby(q.scale(), 4.35f));

    ShootingErrorGraph h;
    h.add(.5f, .8f);
    h.advance(2.5f);
    verifies("a shot stays for its age", h.shots().size() == 1 && nearby(h.shots()[0].age, 2.5f));
    h.add(.1f, 0);
    h.advance(2.5f);
    verifies("older shot leaves after five seconds, newer stays", h.shots().size() == 1 && nearby(h.shots()[0].firing, .1f)
        && nearby(h.shots()[0].age, 2.5f));
    h.advance(10);
    verifies("all shots leave the graph", h.empty() && nearby(h.scale(), ShootingErrorGraph::kMinScale));

    ShootingErrorGraph s;
    s.add(-1, NAN);
    s.add(INFINITY, 2);
    verifies("negative and non-finite errors are zero", s.shots().size() == 2 && nearby(s.shots()[0].total(), 0)
        && nearby(s.shots()[1].firing, 0) && nearby(s.shots()[1].movement, 2));

    ShootingErrorGraph m;
    for (int i = 0; i < 200; i++) m.add(float(i), 0);
    verifies("only the most recent shots are kept", m.shots().size() == ShootingErrorGraph::kMost
        && nearby(m.shots().back().firing, 199));
    m.clear();
    verifies("clear removes every shot", m.empty() && nearby(m.scale(), ShootingErrorGraph::kMinScale));

    Settings a, b;
    a.shootingError = 3;
    const char* file = "shooting_error_tests.ini";
    verifies("the setting is saved and read", saveSettings(a, file) && loadSettings(b, file) && b.shootingError == 3);
    std::remove(file);
    std::printf("%d failure(s)\n", failures);
    return failures != 0;
}
