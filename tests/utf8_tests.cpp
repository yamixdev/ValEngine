// UTF-8 input and glyph boundaries, independent of Win32 and ImGui.
#include "engine/core/utf8.h"
#include <cstdio>
#include <initializer_list>

static int failures = 0;
static void check(const char* label, bool ok) {
    std::printf("%s %s\n", ok ? "ok" : "FAIL", label);
    failures += !ok;
}

int main() {
    // M, Cyrillic yo, CJK, supplementary-plane symbol.
    constexpr std::string_view sample = "M\xd1\x91\xe6\x97\xa5\xf0\x9f\x8e\xb5";
    std::string_view remaining = sample;
    check("mixed string has four code points, not ten bytes", utf8::count(sample) == 4 && sample.size() == 10);
    check("ASCII boundary", utf8::next(remaining) == U'M' && remaining.size() == 9);
    check("Cyrillic boundary", utf8::next(remaining) == 0x451 && remaining.size() == 7);
    check("CJK boundary", utf8::next(remaining) == 0x65e5 && remaining.size() == 4);
    check("supplementary boundary", utf8::next(remaining) == 0x1f3b5 && remaining.empty());
    check("empty text", utf8::count({}) == 0);

    char name[11]{};
    const bool encoded = utf8::append(name, sizeof name, U'M') &&
        utf8::append(name, sizeof name, 0x451) &&
        utf8::append(name, sizeof name, 0x65e5) &&
        utf8::append(name, sizeof name, 0x1f3b5);
    check("manual typing preserves exact UTF-8 at full capacity", encoded && std::string_view(name) == sample);
    check("full input does not split a character or overwrite terminator",
        !utf8::append(name, sizeof name, U'!') && std::string_view(name) == sample);

    char tiny[3] = "A";
    check("too short for Cyrillic including terminator", !utf8::append(tiny, sizeof tiny, 0x451) && std::string_view(tiny) == "A");
    check("last byte of room used for ASCII", utf8::append(tiny, sizeof tiny, 'B') && std::string_view(tiny) == "AB");
    check("controls, surrogates, out-of-range scalars rejected",
        !utf8::append(tiny, sizeof tiny, 0x7f) && !utf8::append(tiny, sizeof tiny, 0xd800)
        && !utf8::append(tiny, sizeof tiny, 0x110000));
    char unterminated[2] = {'x', 'y'};
    check("no writes through invalid nonterminated buffer", !utf8::append(unterminated, sizeof unterminated, 'z')
        && unterminated[0] == 'x' && unterminated[1] == 'y');

    for (const std::string_view bad : {"\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82", "\x80"}) {
        remaining = bad;
        check("malformed UTF-8 consumes input and emits replacement", utf8::next(remaining) == utf8::replacement && remaining.size() < bad.size());
    }
    return failures != 0;
}
