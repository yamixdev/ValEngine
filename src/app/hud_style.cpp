#include "app/hud_style.h"
#include "engine/core/bytes.h"
#include <array>
#include <algorithm>
#include <filesystem>
#include <windows.h>

namespace {
    ImFont* numbers = nullptr;

    enum SystemFace { Segoe, Symbols, Japanese, Impact, kSystemFaces };
    const std::array<Bytes, kSystemFaces>& systemFonts() {
        // The game can recreate ImGui, but these immutable font sources outlive
        // every atlas and are read only once, including the large CJK collection.
        static const auto data = [] {
            std::array<Bytes, kSystemFaces> result;
            wchar_t directory[MAX_PATH]{};
            const UINT length = GetSystemWindowsDirectoryW(directory, MAX_PATH);
            if (!length || length >= MAX_PATH) return result;
            const auto fonts = std::filesystem::path(directory) / L"Fonts";
            const wchar_t* files[]{L"segoeui.ttf", L"seguisym.ttf", L"YuGothM.ttc", L"impact.ttf"};
            for (size_t i = 0; i < result.size(); ++i)
                if (!readWhole(fonts / files[i], result[i])) result[i].clear();
            return result;
        }();
        return data;
    }

    ImFont* addSystemFont(SystemFace face, float size, bool merge = false) {
        const auto& data = systemFonts()[face];
        if (data.size() <= 100) return nullptr;
        ImFontConfig cfg;
        cfg.MergeMode = merge;
        cfg.FontDataOwnedByAtlas = false;
        // The ImGui API takes void*, but does not mutate the source bytes.
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char*>(data.data()), int(data.size()), size, &cfg);
    }

    ImFont* fontOf(hud::Font f) { return f == hud::Font::Number && numbers ? numbers : ImGui::GetFont(); }
    ImVec2 measure(ImFont* font, float size, const char* text) { return font->CalcTextSizeA(size, 1e5f, 0, text); }

    void write(ImDrawList* list, ImFont* font, float size, ImVec2 p, ImU32 color, const char* text) {
        const float shadow = std::max(1.f, size * .04f);
        list->AddText(font, size, {p.x + shadow, p.y + shadow}, IM_COL32(0, 0, 0, (color >> IM_COL32_A_SHIFT) * 3 / 4), text);
        list->AddText(font, size, p, color, text);
    }
}

void hud::mergeSymbols(float size) {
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
    if (!segoeBase) addSystemFont(Segoe, size, true);
    addSystemFont(Symbols, size, true);
    addSystemFont(Japanese, size, true);
}

void hud::loadFonts() {
    if (ImGui::GetIO().Fonts->Fonts.empty()) mergeSymbols(16);  // startup face
    numbers = addSystemFont(Impact, 32);
    if (numbers) mergeSymbols(32);
}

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
