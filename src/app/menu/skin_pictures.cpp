#include "app/menu/skin_pictures.h"
#include "engine/core/file_reader.h"
#include <algorithm>
#include <array>
#include <climits>
#include <chrono>
#include <iterator>
#include <fstream>

namespace {
    using Pixel = std::array<unsigned char, 4>;  // blue, green, red, alpha

    // One block of 4 x 4 of the formats 1 (BC1) and 3 (BC3).
    void openBlock(const unsigned char* b, int format, Pixel (&out)[16]) {
        const unsigned char* c = format == 3 ? b + 8 : b;
        const unsigned c0 = c[0] | c[1] << 8, c1 = c[2] | c[3] << 8;
        int p[4][4]{};
        const auto wide = [](unsigned v, int (&q)[4]) {
            q[0] = int(v & 31) * 255 / 31;
            q[1] = int(v >> 5 & 63) * 255 / 63;
            q[2] = int(v >> 11) * 255 / 31;
            q[3] = 255;
        };
        wide(c0, p[0]);
        wide(c1, p[1]);
        const bool four = c0 > c1 || format == 3;
        for (int k = 0; k < 3; k++) {
            p[2][k] = four ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2;
            p[3][k] = four ? (p[0][k] + 2 * p[1][k]) / 3 : 0;
        }
        p[2][3] = 255;
        p[3][3] = four ? 255 : 0;
        const unsigned places = c[4] | c[5] << 8 | c[6] << 16 | unsigned(c[7]) << 24;
        for (int i = 0; i < 16; i++)
            for (int k = 0; k < 4; k++) out[i][size_t(k)] = static_cast<unsigned char>(p[places >> 2 * i & 3][k]);
        if (format != 3) return;
        int a[8]{b[0], b[1]};
        for (int k = 1; k < 7; k++) a[k + 1] = a[0] > a[1] ? ((7 - k) * a[0] + k * a[1]) / 7 : k < 5 ? ((5 - k) * a[0] + k * a[1]) / 5 : k == 5 ? 0 : 255;
        unsigned long long bits = 0;
        for (int k = 0; k < 6; k++) bits |= static_cast<unsigned long long>(b[2 + k]) << 8 * k;
        for (int i = 0; i < 16; i++) out[i][3] = static_cast<unsigned char>(a[bits >> 3 * i & 7]);
    }

    // The game keeps these pictures in a single size: the smaller ones are made here, or the thin lines would flicker in the small tiles.
    void addSmaller(TextureCpu& t) {
        while (std::max(t.w >> t.mips.size(), t.h >> t.mips.size()) > 8) {
            const std::vector<unsigned char>& big = t.mips.back();
            const int n = int(t.mips.size()), bw = std::max(1, t.w >> (n - 1)), bh = std::max(1, t.h >> (n - 1));
            const int w = std::max(1, t.w >> n), h = std::max(1, t.h >> n);
            std::vector<unsigned char> half(size_t(w) * size_t(h) * 4);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int sum[4]{};
                    for (int k = 0; k < 4; k++) {
                        const auto* p = (&big[(size_t(std::min(2 * y + k / 2, bh - 1)) * size_t(bw)
                            + size_t(std::min(2 * x + k % 2, bw - 1))) * 4]);
                        for (int q = 0; q < 3; q++) sum[q] += p[q] * p[3];  // what is not seen has no color to give
                        sum[3] += p[3];
                    }
                    unsigned char* p = &half[(size_t(y) * size_t(w) + size_t(x)) * 4];
                    for (int q = 0; q < 3; q++) p[q] = static_cast<unsigned char>(sum[3] ? sum[q] / sum[3] : 0);
                    p[3] = static_cast<unsigned char>(sum[3] / 4);
                }
            t.mips.push_back(std::move(half));
        }
    }
}

std::filesystem::path SkinPictures::file(const std::filesystem::path& folder, const std::string& weapon) { return folder / (weapon + ".icons"); }

void SkinPictures::init(ID3D11Device* d, const std::filesystem::path& folder) {
    // No worker captures this object or device; even a pending result from an old
    // folder is rejected via its revision.
    d_ = d;
    folder_ = folder;
    icons_ = {};
    wallpapers_ = {};
    weapons_.clear();
}

void SkinPictures::invalidate(const std::string& weapon) {
    const auto at = weapons_.find(weapon);
    if (at == weapons_.end()) return;
    for (auto& [name, e] : at->second.entries) cache(weapon).drop(e);
    weapons_.erase(at); // a result for this old revision can no longer be published
}

void SkinPictures::beginFrame(bool active) {
    // At most one completed CPU job is uploaded per frame, on the render thread.
    // All eviction happens now, before ImGui has captured any raw SRV handles.
    active_ = active;
    ++frame_;
    work_.beginFrame();
    if (work_.ready()) try {
        Result r = work_.take();
        const auto w = weapons_.find(r.weapon);
        if (w != weapons_.end() && w->second.revision == r.revision) {
            if (r.index) {
                w->second.start = r.catalog.start;
                w->second.entries = std::move(r.catalog.entries);
            } else if (const auto i = w->second.entries.find(r.name); i != w->second.entries.end()) {
                Entry& e = i->second;
                if (!active_ || e.lastFrame + 1 != frame_) e.read = false; // stale/off-screen work is not uploaded
                else if (!r.texture.mips.empty()) {
                    size_t bytes = 0;
                    for (const auto& mip : r.texture.mips) bytes += mip.size();
                    auto& c = cache(r.weapon);
                    if (!c.admit(bytes, kBudget, capacity(r.weapon), frame_ - 1)) {
                        e.read = false;
                        return;
                    }
                    std::vector<TextureCpu> textures;
                    textures.push_back(std::move(r.texture));
                    auto view = createTextures(d_.Get(), textures)[0];
                    c.add(e, bytes);
                    e.image.view = std::move(view);
                    e.image.w = float(e.w);
                    e.image.h = float(e.h);
                }
            }
        }
    } catch (const std::exception&) {} // failed icon stays unavailable until the catalog is refreshed
}

const HudImage* SkinPictures::of(const std::string& weapon, const std::string& color) { return find(weapon, color); }
const HudImage* SkinPictures::square(const std::string& weapon, const std::string& color) { return find(weapon, "#" + color); }
const HudImage* SkinPictures::wallpaper(const std::string& color) { return find(kWallpapers, color); }

const HudImage* SkinPictures::find(const std::string& weapon, const std::string& name) try {
    if (!d_ || !active_) return nullptr;
    const auto [i, isNew] = weapons_.try_emplace(weapon);
    Weapon& w = i->second;
    if (isNew) w.revision = ++revision_;
    if (!w.indexed) {
        if (work_.canSubmit()) w.indexed = work_.submit([path = file(folder_, weapon), weapon, rev = w.revision] {
            Result r;
            r.weapon = weapon; r.revision = rev; r.index = true;
            r.catalog = readIndex(path);
            return r;
        });
        return nullptr;
    }
    const auto at = w.entries.find(name);
    if (at == w.entries.end()) return nullptr;
    Entry& e = at->second;
    e.lastFrame = frame_;
    if (e.resident) {
        cache(weapon).touch(e);
        return &e.image;
    }
    if (!e.read && work_.canSubmit()) {
        const SkinPictureLayout layout = skinPictureLayout(e.format, e.w, e.h);
        if (!layout.input || e.bytes <= 0 || size_t(e.bytes) < layout.input || layout.resident > kBudget) {
            e.read = true; // invalid/oversized input, not a repeatedly retried tile
            return nullptr;
        }
        if (cache(weapon).fits(layout.resident, kBudget, capacity(weapon), frame_ - 1)) e.read = work_.submit([path = file(folder_, weapon), weapon, name, rev = w.revision, start = w.start, info = static_cast<const Info&>(e)] {
            Result r;
            r.weapon = weapon; r.name = name; r.revision = rev;
            r.texture = decode(path, start, info);
            return r;
        });
    }
    return nullptr;
} catch (const std::exception&) { return nullptr; }

SkinPictures::Weapon SkinPictures::readIndex(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    FileReader l;
    l.b.resize(1 << 20); // the list is much smaller than this
    f.read(l.b.data(), std::streamsize(l.b.size()));
    l.b.resize(size_t(f.gcount()));
    char mark[4];
    l.copy(mark, 4);
    if (std::memcmp(mark, kVersion, 4)) return {};
    Weapon w;
    for (size_t n = l.count(28); n-- > 0;) {
        const std::string key = l.text();
        Entry& e = w.entries[key];
        e.format = l.one<int>();
        e.w = l.one<int>();
        e.h = l.one<int>();
        e.from = l.one<long long>();
        e.bytes = l.one<int>();
    }
    w.start = static_cast<long long>(l.p);
    return w;
}

TextureCpu SkinPictures::decode(const std::filesystem::path& path, long long start, const Info& e) {
    const auto layout = skinPictureLayout(e.format, e.w, e.h);
    if (!layout.input || layout.resident > kBudget || e.bytes <= 0 || size_t(e.bytes) < layout.input) return {};
    std::vector<unsigned char> raw(layout.input);
    std::ifstream f(path, std::ios::binary);
    if (e.from < 0 || e.from > LLONG_MAX - start) return {};
    f.seekg(start + e.from);
    if (!f.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) return {};
    TextureCpu t;
    t.format = e.format;
    t.w = e.w;
    t.h = e.h;
    t.srgb = 0;
    const size_t across = size_t(e.w + 3) / 4, down = size_t(e.h + 3) / 4, block = e.format == 1 ? 8 : 16;
    if (e.format == 1 || e.format == 3) {
        std::vector<unsigned char> open(size_t(e.w) * size_t(e.h) * 4);
        Pixel p[16];
        for (size_t by = 0; by < down; by++)
            for (size_t bx = 0; bx < across; bx++) {
                openBlock(&raw[(by * across + bx) * block], e.format, p);
                for (size_t k = 0; k < 16; k++)
                    if (const size_t x = bx * 4 + k % 4, y = by * 4 + k / 4; x < size_t(e.w) && y < size_t(e.h))
                        std::memcpy(&open[(y * size_t(e.w) + x) * 4], p[k].data(), 4);
            }
        raw = std::move(open);
        t.format = 87;
    }
    t.mips.push_back(std::move(raw));
    if (t.format == 87) addSmaller(t);
    return t;
}
