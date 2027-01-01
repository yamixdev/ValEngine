// Exercise the real Windows font loader and ImGui's CPU atlas with no window,
// D3D device, game assets or renderer. Dynamic texture baking is enabled just
// like the DX11 backend, but no GPU texture is created.
#include "app/hud_style.h"
#include <cstdio>

static int failures = 0;
static void check(const char* label, bool ok) {
    std::printf("%s %s\n", ok ? "ok" : "FAIL", label);
    failures += !ok;
}

static bool cyrillic(ImFont* face, float size) {
    if (!face) return false;
    ImFontBaked* baked = face->GetFontBaked(size);
    if (!baked) return false;
    for (const ImWchar c : {ImWchar(0x410), ImWchar(0x430), ImWchar(0x42f), ImWchar(0x44f),
        ImWchar(0x401), ImWchar(0x451)}) {
        // FindGlyph() may give us the replacement character; require the
        // real visible glyph, including both forms of Cyrillic yo.
        const ImFontGlyph* g = baked->FindGlyphNoFallback(c);
        if (!g || g->Codepoint != c || !g->Visible || g->AdvanceX <= 0) return false;
    }
    return true;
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
    check("startup plus optional Impact font", startupFaces <= 2);

    ImFont* synthetic[5]{};
    for (ImFont*& face : synthetic) {
        ImFontConfig basic;
        basic.SizePixels = 32;
        // The small embedded bitmap font is intentionally missing Cyrillic.
        face = atlas->AddFontDefaultBitmap(&basic);
        if (!face) {
            check("synthetic font", false);
            continue;
        }
        check("synthetic font requires fallback", !face->IsGlyphInFont(0x451));
        hud::mergeSymbols(32);
    }

    if (synthetic[0] && synthetic[1]) {
        bool shared = synthetic[0]->Sources.Size == synthetic[1]->Sources.Size && synthetic[0]->Sources.Size >= 2;
        for (int i = 1; shared && i < synthetic[0]->Sources.Size; ++i)
            shared &= synthetic[0]->Sources[i]->FontData == synthetic[1]->Sources[i]->FontData;
        check("fallback sources share the same immutable bytes across faces", shared);
    }

    ImGui::NewFrame();
    if (startupFaces >= 1) check("early startup font bakes Cyrillic glyphs", cyrillic(atlas->Fonts[0], 16));
    if (startupFaces == 2) check("Impact face bakes Cyrillic glyphs", cyrillic(atlas->Fonts[1], 32));
    for (ImFont* face : synthetic)
        check("synthetic HUD face bakes Cyrillic at menu and HUD sizes", cyrillic(face, 16) && cyrillic(face, 32));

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
