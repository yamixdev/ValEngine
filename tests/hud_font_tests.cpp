// Exercise the real Windows font loader and ImGui's CPU atlas with no window,
// D3D device, game assets or renderer. Dynamic texture baking is enabled just
// like the DX11 backend, but no GPU texture is created.
#include "app/hud_style.h"
#include "app/game_hud/hud_art.h"
#include <cstdio>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <windows.h>

static int failures = 0;
static void check(const char* label, bool ok) {
    std::printf("%s %s\n", ok ? "ok" : "FAIL", label);
    failures += !ok;
}

static bool cyrillic(ImFont* face, float size) {
    if (!face) return false;
    ImFontBaked* baked = face->GetFontBaked(size);
    if (!baked) return false;
    for (ImWchar c = 0x401; c <= 0x451; ++c) {
        if ((c > 0x401 && c < 0x410) || c == 0x450) continue;
        // FindGlyph() may give us the replacement character; require the
        // real visible glyph, including both forms of Cyrillic yo.
        const ImFontGlyph* g = baked->FindGlyphNoFallback(c);
        if (!g || g->Codepoint != c || !g->Visible || g->AdvanceX <= 0) return false;
    }
    return true;
}

static bool usesSource(ImFont* face, ImWchar c, const char* source) {
    if (!face) return false;
    const ImFontGlyph* g = face->GetFontBaked(32)->FindGlyphNoFallback(c);
    return g && std::strcmp(face->Sources[g->SourceIdx]->Name, source) == 0;
}

static bool originalLatin(ImFont* face) {
    if (!face) return false;
    const ImFontGlyph* g = face->GetFontBaked(32)->FindGlyphNoFallback('A');
    return g && g->SourceIdx == 0;
}

static bool originalRussian(ImFont* face) {
    if (!face) return false;
    const ImFontGlyph* g = face->GetFontBaked(32)->FindGlyphNoFallback(0x451);
    return g && g->SourceIdx == 0;
}

static bool capHeightNear(ImFont* face, float relativeHeight) {
    if (!face) return false;
    const ImFontGlyph* g = face->GetFontBaked(64)->FindGlyphNoFallback(0x41d); // Cyrillic capital En
    return g && g->Y1 - g->Y0 > (relativeHeight - .06f) * 64 && g->Y1 - g->Y0 < (relativeHeight + .06f) * 64;
}

static bool systemHas(const wchar_t* name) {
    wchar_t directory[MAX_PATH]{};
    const UINT length = GetSystemWindowsDirectoryW(directory, MAX_PATH);
    return length && length < MAX_PATH && std::filesystem::is_regular_file(std::filesystem::path(directory) / L"Fonts" / name);
}

static void exercise() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {640, 480};
    io.DeltaTime = 1.f / 60;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImFontAtlas* atlas = io.Fonts;
    hud::loadFonts();
    const int startupFaces = atlas->Fonts.Size;
    check("startup font loaded", startupFaces >= 1);
    const bool impact = systemHas(L"impact.ttf"), consolas = systemHas(L"consola.ttf");
    check("exactly the startup, optional Impact and optional code faces", startupFaces == 1 + int(impact) + int(consolas));
    ImFont* code = consolas ? hud::codeFont() : nullptr;
    if (consolas) check("code uses its own shared Consolas source",
        code && code == atlas->Fonts[startupFaces - 1] && std::strcmp(code->Sources[0]->Name, "consola.ttf") == 0
        && !code->Sources[0]->FontDataOwnedByAtlas);

    ImFont* synthetic[5]{};
    const hud::FallbackStyle styles[] = {hud::FallbackStyle::Regular, hud::FallbackStyle::Medium,
        hud::FallbackStyle::Bold, hud::FallbackStyle::Light, hud::FallbackStyle::Title};
    for (int i = 0; i < 5; ++i) {
        ImFont*& face = synthetic[i];
        ImFontConfig basic;
        basic.SizePixels = 32;
        // The small embedded bitmap font is intentionally missing Cyrillic.
        face = atlas->AddFontDefaultBitmap(&basic);
        if (!face) {
            check("synthetic font", false);
            continue;
        }
        check("synthetic font requires fallback", !face->IsGlyphInFont(0x451));
        hud::mergeSymbols(32, styles[i]);
    }

    if (synthetic[0] && synthetic[1] && systemHas(L"bahnschrift.ttf")) {
        bool shared = synthetic[0]->Sources.Size == synthetic[1]->Sources.Size && synthetic[0]->Sources.Size >= 2;
        for (int i = 1; shared && i < synthetic[0]->Sources.Size; ++i)
            shared &= synthetic[0]->Sources[i]->FontData == synthetic[1]->Sources[i]->FontData;
        check("fallback sources share the same immutable bytes across faces", shared);
    }

    // A native font with Russian glyphs (from Windows, no game assets needed)
    // must keep its own Cyrillic glyphs, even for the title style. The native
    // source's immutable bytes are already retained by the startup loader.
    ImFont* native = nullptr;
    if (std::strcmp(atlas->Fonts[0]->Sources[0]->Name, "segoeui.ttf") == 0) {
        const auto* base = atlas->Fonts[0]->Sources[0];
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        native = atlas->AddFontFromMemoryTTF(base->FontData, base->FontDataSize, 32, &cfg);
        if (native) {
            check("native font supports Russian before fallbacks", native->IsGlyphInFont(0x451));
            hud::mergeSymbols(32, hud::FallbackStyle::Title);
            for (int i = 1; i < native->Sources.Size; ++i)
                check("a native Russian face gets no style-only source", native->Sources[i]->GlyphExcludeRanges == nullptr);
        }
    }

    HudArt art;
    if (native) {
        // Use a system face as synthetic pack data. Do not retain any pointer
        // to an atlas source across AddFont calls, which can move the sources.
        auto pack = std::make_shared<HudPack>();
        const auto* base = native->Sources[0];
        const char* bytes = static_cast<const char*>(base->FontData);
        for (auto& face : pack->fonts) face.assign(bytes, bytes + base->FontDataSize);
        pack->heights.fill(1.2f);
        const auto menu = pack->menuCues();
        check("menu cues are a disjoint view of the pack", menu.data() == &pack->sounds[HudArt::MenuHover]
            && menu.size() + pack->gameCues().size() == HudArt::kSounds);
        const auto sample = [](SoundEvent& e) {
            auto& v = e.voices.emplace_back().variations.emplace_back();
            v.pcm = {100, 200};
            return v.pcm.data();
        };
        const short* tick = sample(pack->sounds[HudArt::ChatTick]);
        const short* click = sample(pack->sounds[HudArt::MenuClick]);
        const auto* font = pack->fonts[HudArt::Title].data();
        art.use(std::move(pack));
        check("HUD and menu keep original PCM addresses after ownership transfer",
            art.sounds[HudArt::ChatTick].voices[0].variations[0].pcm.data() == tick
            && menu[HudArt::MenuClick - HudArt::MenuHover].voices[0].variations[0].pcm.data() == click
            && tick[1] == 200 && click[1] == 200);
        const auto* title = art.font(HudArt::Title)->Sources[0];
        check("atlas borrows the exact title source", title->FontData == font && !title->FontDataOwnedByAtlas);
    }
    ImGui::NewFrame();
    if (art.ready()) check("borrowed title still bakes after ownership transfer", cyrillic(art.font(HudArt::Title), 32));
    if (startupFaces >= 1) check("early startup font bakes Cyrillic glyphs", cyrillic(atlas->Fonts[0], 16));
    if (impact) check("Impact face bakes Cyrillic glyphs", cyrillic(atlas->Fonts[1], 32));
    if (consolas) {
        check("code face bakes Cyrillic glyphs", cyrillic(code, 20));
        auto* baked = code ? code->GetFontBaked(20) : nullptr;
        const auto* narrow = baked ? baked->FindGlyphNoFallback('i') : nullptr;
        const bool narrowOriginal = narrow && narrow->SourceIdx == 0;
        const float advance = narrow ? narrow->AdvanceX : 0;
        const auto* wide = baked ? baked->FindGlyphNoFallback('W') : nullptr;
        check("code face retains monospaced Latin glyphs", narrowOriginal && wide && wide->SourceIdx == 0
            && std::abs(advance - wide->AdvanceX) < .001f);
    }
    for (ImFont* face : synthetic) {
        check("synthetic HUD face bakes Cyrillic at menu and HUD sizes", cyrillic(face, 16) && cyrillic(face, 32));
        check("Latin stays in the original face", originalLatin(face));
    }
    if (native) check("native Cyrillic glyphs stay in the original source", originalRussian(native));
    if (systemHas(L"bahnschrift.ttf")) {
        check("regular and medium use the shared DIN-like system fallback", usesSource(synthetic[0], 0x451, "bahnschrift.ttf")
            && usesSource(synthetic[1], 0x451, "bahnschrift.ttf"));
    }
    if (systemHas(L"segoeuib.ttf")) check("bold preserves a heavier Cyrillic face", usesSource(synthetic[2], 0x451, "segoeuib.ttf"));
    if (systemHas(L"segoeuil.ttf")) check("light preserves a lighter Cyrillic face", usesSource(synthetic[3], 0x451, "segoeuil.ttf"));
    if (systemHas(L"impact.ttf")) check("title uses a condensed heavy Cyrillic face", usesSource(synthetic[4], 0x451, "impact.ttf"));
    if (systemHas(L"bahnschrift.ttf")) check("DIN-like Cyrillic capitals have comparable cap height", capHeightNear(synthetic[0], .68f));
    if (systemHas(L"segoeuib.ttf")) check("bold Cyrillic capitals have comparable cap height", capHeightNear(synthetic[2], .68f));
    if (systemHas(L"segoeuil.ttf")) check("light Cyrillic capitals have comparable cap height", capHeightNear(synthetic[3], .68f));
    if (systemHas(L"impact.ttf")) check("condensed Cyrillic capitals match the title height", capHeightNear(synthetic[4], .70f));

    // Exercises the actual number-font selection (Impact or the startup
    // fallback on systems without it) through the normal draw path.
    const int before = ImGui::GetBackgroundDrawList()->VtxBuffer.Size;
    hud::draw(hud::Font::Number, {100, 100}, 32, hud::kWhite, "\xd0\x81\xd1\x91");
    check("number style draws text vertices", ImGui::GetBackgroundDrawList()->VtxBuffer.Size > before);
    ImGui::EndFrame();
    ImGui::DestroyContext();
}

int main() {
    // The application sometimes recreates the UI context: test reuse of the
    // shared font memory and resetting the number font in another context.
    exercise();
    exercise();
    return failures != 0;
}
