#include "app/hud_style.h"
#include "engine/core/bytes.h"
#include <array>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <fstream>
#include <windows.h>

namespace {
    ImFont *numbers = nullptr, *code = nullptr;

    enum SystemFace { Segoe, Symbols, Japanese, Impact, Bahnschrift, SegoeBold, SegoeLight, SegoeMedium, Consolas, kSystemFaces };
    constexpr const char* kFiles[]{"segoeui.ttf", "seguisym.ttf", "YuGothM.ttc", "impact.ttf",
        "bahnschrift.ttf", "segoeuib.ttf", "segoeuil.ttf", "seguisb.ttf", "consola.ttf"};

    const Bytes& systemFont(SystemFace face) {
        // The same immutable font source is shared by every merged face and
        // survives an ImGui restart. Only read an optional face when requested.
        struct Cached { std::once_flag once; Bytes data; };
        static std::array<Cached, kSystemFaces> cache;
        Cached& entry = cache[face];
        std::call_once(entry.once, [&] {
            wchar_t directory[MAX_PATH]{};
            const UINT length = GetSystemWindowsDirectoryW(directory, MAX_PATH);
            if (!length || length >= MAX_PATH) return;
            if (!readWhole(std::filesystem::path(directory) / L"Fonts" / kFiles[face], entry.data)) entry.data.clear();
        });
        return entry.data;
    }

    ImFont* addSystemFont(SystemFace face, float size, bool merge = false, bool cyrillicOnly = false, float scale = 1.f) {
        const auto& data = systemFont(face);
        if (data.size() <= 100) return nullptr;
        ImFontConfig cfg;
        cfg.MergeMode = merge;
        cfg.FontDataOwnedByAtlas = false;
        std::snprintf(cfg.Name, sizeof cfg.Name, "%s", kFiles[face]);
        // Preserve the existing fallback order for all non-Cyrillic glyphs.
        // The original face is always source zero and is never excluded.
        static constexpr ImWchar outsideCyrillic[]{1, 0x03ff, 0x0530, IM_UNICODE_CODEPOINT_MAX, 0};
        if (cyrillicOnly) cfg.GlyphExcludeRanges = outsideCyrillic;
        cfg.ExtraSizeScale = scale;
        // The ImGui API takes void*, but does not mutate the source bytes.
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char*>(data.data()), int(data.size()), size, &cfg);
    }

    bool coversRussian(ImFont* face) {
        if (!face || !face->IsGlyphInFont(0x401) || !face->IsGlyphInFont(0x451)) return false;
        for (ImWchar c = 0x410; c <= 0x44f; ++c)
            if (!face->IsGlyphInFont(c)) return false;
        return true;
    }

    void mergeStyledCyrillic(float size, hud::FallbackStyle style) {
        using Style = hud::FallbackStyle;
        // DIN Next and Tungsten in the HUD pack can lack Russian glyphs. Match
        // DIN's geometric design and weight where possible, and use the
        // condensed Impact already used by the game for heavy numbers as the
        // Tungsten substitute. Scales align the cap heights to the Latin faces
        // (Segoe at the same line size is notably shorter than DIN).
        const auto add = [&](SystemFace face, float scale) { return addSystemFont(face, size, true, true, scale); };
        switch (style) {
        case Style::Regular:
            if (add(Bahnschrift, .96f)) return;
            break;
        case Style::Medium:
            if (add(Bahnschrift, .96f) || add(SegoeMedium, 1.29f)) return;
            break;
        case Style::Bold:
            if (add(SegoeBold, 1.29f)) return;
            break;
        case Style::Light:
            if (add(SegoeLight, 1.29f)) return;
            break;
        case Style::Title:
            if (add(Impact, 1.08f) || add(SegoeBold, 1.33f)) return;
            break;
        default: return;
        }
        add(Segoe, style == Style::Title ? 1.33f : 1.29f);
    }

    // Chinese faces share the font bytes. Load them only on the first opt-in.
    std::vector<char> readFont(std::initializer_list<const char*> names) {
        wchar_t windows[MAX_PATH];
        const UINT n = GetWindowsDirectoryW(windows, MAX_PATH);
        if (!n || n >= MAX_PATH) return {};
        for (const char* file : names) {
            std::ifstream in(std::filesystem::path(windows) / "Fonts" / file, std::ios::binary | std::ios::ate);
            if (!in || in.tellg() <= 0) continue;
            std::vector<char> bytes(static_cast<size_t>(in.tellg()));
            if (in.seekg(0).read(bytes.data(), std::streamsize(bytes.size()))) return bytes;
        }
        return {};
    }

    std::vector<char>& chineseFont(bool bold = false) {
        if (bold) {
            static auto heavy = readFont({"msyhbd.ttc"});
            if (!heavy.empty()) return heavy;
        }
        static auto regular = readFont({"msyh.ttc", "simsun.ttc", "simhei.ttf"});
        return regular;
    }

    ImFont* fontOf(hud::Font f) { return f == hud::Font::Number && numbers ? numbers : ImGui::GetFont(); }
    ImVec2 measure(ImFont* font, float size, const char* text) { return font->CalcTextSizeA(size, 1e5f, 0, text); }

    void write(ImDrawList* list, ImFont* font, float size, ImVec2 p, ImU32 color, const char* text) {
        const float shadow = std::max(1.f, size * .04f);
        list->AddText(font, size, {p.x + shadow, p.y + shadow}, IM_COL32(0, 0, 0, (color >> IM_COL32_A_SHIFT) * 3 / 4), text);
        list->AddText(font, size, p, color, text);
    }
}

bool hud::canDisplay(Language language) {
    return language != Language::Chinese || !chineseFont().empty();
}

std::vector<std::string> hud::languageNames() {
    std::vector<std::string> names;
    for (int i = 0; i < int(Language::Count); i++) names.push_back(localeInfo(Language(i)).name);
    // The others can offer Chinese without loading a Chinese font.
    if (!inChinese()) names[size_t(Language::Chinese)] = "Simplified Chinese";
    names[size_t(Language::System)] = tr("System");
    return names;
}

void hud::mergeChinese(float size, bool bold, ImFont* input) {
    if (!inChinese() && !input) return;
    auto& data = chineseFont(bold);
    if (data.empty()) return;
    ImFontConfig merge;
    merge.MergeMode = true;
    merge.DstFont = input;
    static constexpr ImWchar nonCjk[]{1, 0x2dff, 0x3100, 0x33ff, 0xa000, 0xf8ff, 0xfb00, 0xfeff, 0xfff0, IM_UNICODE_CODEPOINT_MAX, 0};
    merge.GlyphExcludeRanges = nonCjk;
    merge.FontDataOwnedByAtlas = false;
    merge.ExtraSizeScale = 1.14f;
    merge.OversampleH = merge.OversampleV = 2;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data.data(), int(data.size()), size, &merge);
}

void hud::mergeSymbols(float size, FallbackStyle style) {
    // ImGui 1.93 bakes glyphs on demand, so these fallback sources add the
    // requested characters without pre-rasterizing their entire alphabets.
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    bool segoeBase = false;
    if (atlas->Fonts.empty()) {
        segoeBase = addSystemFont(Segoe, size) != nullptr;
        if (!segoeBase) {
            ImFontConfig basic;
            basic.SizePixels = size;
            atlas->AddFontDefault(&basic);
        }
    }
    if (style != FallbackStyle::Default && !coversRussian(atlas->Fonts.back())) mergeStyledCyrillic(size, style);
    if (!segoeBase) addSystemFont(Segoe, size, true);
    mergeChinese(size, style == FallbackStyle::Bold || style == FallbackStyle::Medium || style == FallbackStyle::Title);
    addSystemFont(Symbols, size, true);
    addSystemFont(Japanese, size, true);
}

float hud::paragraph(ImDrawList* list, ImFont* font, float size, ImVec2 at, float wrap, const std::string& text, ImU32 color) {
    list->AddText(font, size, at, color, text.c_str(), nullptr, wrap);
    return font->CalcTextSizeA(size, 1e5f, wrap, text.c_str()).y;
}

void hud::loadFonts() {
    if (ImGui::GetIO().Fonts->Fonts.empty()) { mergeSymbols(16); }  // startup face
    numbers = addSystemFont(Impact, 32);
    if (numbers) { mergeSymbols(32); }
    code = addSystemFont(Consolas, 20);
    if (code) mergeSymbols(20);
}

ImFont* hud::codeFont() { return code ? code : ImGui::GetFont(); }

void hud::draw(Font f, ImVec2 c, float size, ImU32 color, const char* text, ImDrawList* list) {
    ImFont* font = fontOf(f);
    const ImVec2 t = measure(font, size, text);
    write(list ? list : ImGui::GetBackgroundDrawList(), font, size, {c.x - t.x / 2, c.y - t.y / 2}, color, text);
}

void hud::drawLeft(Font f, ImVec2 p, float size, ImU32 color, const char* text) {
    write(ImGui::GetBackgroundDrawList(), fontOf(f), size, {p.x, p.y - size / 2}, color, text);
}

std::string hud::shortened(std::string text, float size, float width) {
    const auto isWide = [&](const std::string& t) { return measure(ImGui::GetFont(), size, t.c_str()).x > width; };
    if (!isWide(text)) return text;
    do {
        while (!text.empty() && (text.back() & 0xC0) == 0x80) text.pop_back();  // whole UTF-8 characters
        if (!text.empty()) text.pop_back();
    } while (!text.empty() && isWide(text + "..."));
    return text + "...";
}

void hud::drawRow(ImVec2 c, const std::vector<Piece>& pieces) {
    const auto ascent = [](const Piece& p) { return fontOf(p.font)->GetFontBaked(p.size)->Ascent; };
    float width = 0;
    const Piece* tallest = nullptr;
    for (const Piece& p : pieces) {
        width += (&p == &pieces.front() ? 0 : p.gap) + measure(fontOf(p.font), p.size, p.text.c_str()).x;
        if (!tallest || p.size > tallest->size) tallest = &p;
    }
    if (!tallest) return;
    const float base = c.y - tallest->size / 2 + ascent(*tallest);
    float x = c.x - width / 2;
    for (const Piece& p : pieces) {
        if (&p != &pieces.front()) x += p.gap;
        write(ImGui::GetBackgroundDrawList(), fontOf(p.font), p.size, {x, base - ascent(p)}, p.color, p.text.c_str());
        x += measure(fontOf(p.font), p.size, p.text.c_str()).x;
    }
}

void hud::drawPair(ImVec2 c, float size, const std::string& main, const std::string& with, ImU32 color) {
    drawRow(c, {{main, size, color}, {with, size * .62f, kLilac, Font::Number, size * .41f}});
}

void hud::drawStats(ImVec2 c, const std::vector<Stat>& stats, float size, float spacing, float nameSize) {
    float x = c.x - spacing * float(stats.size() - 1) / 2;
    for (const Stat& s : stats) {
        draw(Font::Number, {x, c.y}, size, s.color, s.value.c_str());
        draw(Font::Text, {x, c.y + size * .5f + nameSize * .8f}, nameSize, kPale, s.name);
        x += spacing;
    }
}
