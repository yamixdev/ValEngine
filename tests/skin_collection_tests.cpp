#include "app/menu/skin_catalog.h"
#include "app/menu/skin_picture_work.h"
#include "app/menu/skin_picture_layout.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

namespace {
void check(bool yes, const char* text) {
    if (!yes) { std::cerr << text << '\n'; std::exit(1); }
}
void catalogTest() {
    std::map<std::string, SkinCatalog> all;
    auto& c = all.try_emplace("weapon", std::vector<Skin>{{"Blue", "b", ""}, {"Red", "r", ""},
        {"Blue (Variant Yellow)", "by", ""}, {"Standard", "s", ""}, {"Red (Variant Two)", "r2", ""}}).first->second;
    const auto& f = c.families();
    check(f.size() == 4 && f[0].name == "Standard" && f[0].looks[0] == nullptr, "standard look remains separate");
    check(f[1].name == "Blue" && f[2].name == "Red" && f[3].looks[0]->color == "s", "first encounter order preserved");
    check(f[1].looks.size() == 2 && f[1].looks[0]->color == "b" && f[1].looks[1]->color == "by", "nonadjacent variants grouped in source order");
    int calls = 0;
    const auto yellow = [&](const char* n) { ++calls; return std::string_view(n).find("Yellow") != std::string_view::npos; };
    check(c.filtered("Yellow", yellow) == std::vector<size_t>{1}, "variant search matches family");
    const auto& matches = c.matching("Yellow", "", Language::English, [](const Skin* skin) { return skin && skin->name.find("Yellow") != std::string::npos; });
    check(matches.size() == 1 && matches[0].family == 1 && matches[0].skin->color == "by", "variant query previews the matching color");
    const auto& equipped = c.matching("Blue", "by", Language::English, [](const Skin* skin) { return skin && skin->name.starts_with("Blue"); });
    check(equipped.size() == 1 && equipped[0].skin->color == "by", "matching equipped variant is preferred");
    std::string selection = "by";
    const auto blue = [](const Skin* s) { return s && s->name.starts_with("Blue"); };
    c.matching("Blu", "b", Language::English, blue, &selection);
    check(selection == "by", "refining the query keeps a matching manually selected variant");
    c.matching("", "b", Language::English, [](const Skin*) { return true; }, &selection);
    check(selection == "by", "clearing search does not revert to the equipped variant");
    c.matching("Blue", "b", Language::English, blue, &selection);
    const int first = calls;
    check(c.filtered("Yellow", yellow) == std::vector<size_t>{1} && calls == first, "unchanged search performs no skin checks");
    check(&c.families() == &f && &c.selected("r2") == &f[2], "selected hidden family remains available");
    check(&c.selected("missing") == &f[0], "missing selection falls back to standard");
    check(c.filtered("all", [](const char*) { return true; }).size() == 4, "changed query refreshes filter");
    all.erase("weapon");
    auto& replacement = all.try_emplace("weapon", std::vector<Skin>{{"Blue", "B", ""}, {"Red", "R", ""},
        {"Blue (Variant Yellow)", "BY", ""}, {"Standard", "S", ""}, {"Red (Variant Two)", "R2", ""}}).first->second;
    check(replacement.selected("BY").looks[1]->color == "BY" && replacement.selected("by").looks[0] == nullptr, "same-size revision does not retain pointers or colors");
    check(replacement.queryChanged("Blue"), "a replacement catalog must reapply an unchanged query");
    replacement.matching("Blue", "B", Language::English, blue, &selection);
    check(selection == "B" && !replacement.queryChanged("Blue"), "details follow the visible match after reload");
    int repeated = 0;
    replacement.matching("Blue", "B", Language::English, [&](const Skin* s) { ++repeated; return blue(s); }, &selection);
    check(!repeated, "stable production search performs no skin checks");
    selection.clear();
    replacement.matching("стандарт,Blue", "B", Language::Russian, [&](const Skin* s) { return !s || blue(s); }, &selection);
    check(selection.empty(), "standard is visible in the Russian search");
    replacement.matching("стандарт,Blue", "B", Language::English, blue, &selection);
    check(selection == "B", "language change hides the localized standard match and updates details");
    check(replacement.filtered("Yellow", yellow) == std::vector<size_t>{1} && calls > first, "same-size replacement refilters");
    // Synthetic large catalog: stable query traverses only visible rows, not thousands of families.
    std::vector<Skin> synthetic;
    for (int i = 0; i < 3000; ++i) synthetic.push_back({"Family " + std::to_string(i), std::to_string(i), ""});
    SkinCatalog large(std::move(synthetic));
    int passes = 0;
    const auto accept = [&](const char*) { ++passes; return true; };
    check(large.filtered("", accept).size() == 3001 && passes == 3001, "all large families present");
    for (int i = 0; i < 100; ++i) large.filtered("", accept);
    check(passes == 3001, "100 stable frames perform zero repeated filter passes");
}
void viewportTest() {
    for (size_t n : {size_t(0), size_t(1), size_t(22), size_t(3001)}) {
        for (float scroll : {0.f, 1.f, 123.f, 124.f, 125.f, 131.f, 132.f, 704.f, 1745.75f, 130000.f}) {
            const float top = 249 - scroll;
            const auto [begin, end] = skinVisibleRange(n, top, 249, 953, 124, 132);
            std::vector<size_t> expected, actual;
            for (size_t i = 0; i < n; ++i) {
                float y = top + float(i / 3) * 132;
                if (y + 124 > 249 && y < 953) expected.push_back(i);
            }
            for (size_t i = begin; i < end; ++i) actual.push_back(i);
            check(expected == actual, "viewport range matches original full scan including boundaries");
            check(actual.size() <= 21, "only at most 21 tiles in viewport");
        }
    }
}
struct Entry {
    size_t resident = 0;
    unsigned long long lastFrame = 0;
    std::list<Entry*>::iterator at{};
    bool discarded = false;
    void discard() { discarded = true; }
};
void residencyTest() {
    Entry a, b, c;
    SkinPictureResidency<Entry> lru;
    lru.add(a, 16); lru.add(b, 16); lru.add(c, 16);
    a.lastFrame = c.lastFrame = 2;
    lru.touch(a);
    check(!a.discarded && !b.discarded && !c.discarded, "lookup never discards an SRV referenced by this frame");
    check(lru.admit(16, 48, 3, 2), "unseen LRU can be reclaimed");
    check(b.discarded && a.resident == 16 && c.resident == 16 && lru.bytes == 32, "least recently used invisible entry evicted at frame boundary");
    lru.drop(c);
    check(c.discarded && lru.bytes == 16 && lru.lru.size() == 1, "invalidation releases exact resident resource");
    check(!lru.fits(129, 128, 4, 2), "oversized texture rejected before decode/upload");
    lru.drop(a);
    lru.add(a, 80);
    a.lastFrame = 10;
    // Visible A,B,C,... exceed budget. B cannot fit because A is pinned, but C
    // is small enough. No A/B repeatedly evicting each other and starving C.
    check(!lru.fits(80, 128, 4, 10), "visible large tile does not evict visible A");
    check(lru.admit(32, 128, 4, 10), "later smaller missing tile can be admitted");
    lru.add(c, 32); c.lastFrame = 10;
    for (unsigned long long frame = 11; frame != 30; ++frame) {
        a.lastFrame = c.lastFrame = frame;
        check(!lru.fits(80, 128, 4, frame - 1), "over-budget demand remains stable for repeated frames");
    }
    check(lru.admit(80, 128, 4, 30), "scroll away: previously visible entries now evictable");
    lru.add(b, 80);
    check(lru.bytes <= 128 && lru.lru.size() <= 4, "bounded admission including after scrolling");
}
void layoutTest() {
    check(skinPictureLayout(1, 4, 4).input == 8 && skinPictureLayout(1, 4, 4).resident == 64, "BC1 sizes");
    check(skinPictureLayout(3, 5, 6).input == 64 && skinPictureLayout(3, 5, 6).resident == 120, "BC3 partial blocks and RGBA bytes");
    const auto rgba = skinPictureLayout(87, 32, 32);
    check(rgba.input == 4096 && rgba.resident == 4096 + 1024, "BGRA mip size parity");
    check(skinPictureLayout(7, 32, 32).resident == 1024, "BC7 stays compressed");
    check(skinPictureLayout(3, 8192, 8192).resident > (128u << 20), "large BC3 rejected using decoded size, not compressed input");
    check(skinPictureLayout(4, 5, 6).input == 32, "BC4 partial blocks");
    for (int bc : {5, 6, 7}) check(skinPictureLayout(bc, 5, 6).input == 64, "BC5/6/7 partial blocks");
    check(skinPictureLayout(61, 5, 6).input == 30, "R8 bytes");
    const auto legacyR16 = skinPictureLayout(56, 16, 16);
    check(legacyR16.input == 512 && legacyR16.resident == 512, "legacy R16 one-face icon retains exact layout");
    check(skinPictureLayout(10, 5, 6).input == 240, "RGBA16F bytes");
    for (int bad : {0, 2, 8, 110, -1}) check(!skinPictureLayout(bad, 16, 16).input, "unsupported formats cannot reach createTextures");
    check(!skinPictureLayout(1, 8193, 2).input && !skinPictureLayout(3, -1, 32).input, "invalid dimensions rejected");
}

void workTest() {
    SkinPictureWork<int> slot;
    std::promise<void> release;
    auto allowed = release.get_future();
    const auto owner = std::this_thread::get_id();
    check(slot.submit([gate = std::move(allowed), owner]() mutable { gate.wait(); return std::this_thread::get_id() != owner ? 7 : -1; }), "job submitted");
    check(!slot.ready(), "pending CPU job polled nonblocking");
    check(!slot.submit([] { return 1; }), "no second submission in frame");
    slot.beginFrame();
    check(!slot.submit([] { return 1; }), "no queued stale job while worker active");
    release.set_value();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!slot.ready() && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    check(slot.ready() && slot.take() == 7, "result completed on worker, consumed by owner");
    check(slot.submit([] { return 8; }), "next frame can submit replacement after consumption");
    check(!slot.submit([] { return 9; }), "only one new submission this frame");
}
}
int main() {
    catalogTest(); viewportTest(); residencyTest(); layoutTest(); workTest();
    std::cout << "skin collection tests passed\n";
}
