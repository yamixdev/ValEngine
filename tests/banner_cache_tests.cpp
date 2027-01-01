#include "game/ui/kill_banner.h"
#include <cstdio>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

int main() {
    P<ID3D11Device> device;
    P<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
        &device, nullptr, &context))) return 1;
    const auto folder = fs::temp_directory_path() / ("banner-cache-" + std::to_string(GetCurrentProcessId()));
    if (!fs::create_directory(folder)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{folder};
    fs::create_directory(folder / "tex");
    std::ofstream(folder / "list.txt") << "first\tdefault\ttest\nsecond\tdefault\ttest\n";
    {
        // A shared 1x1 BGRA texture and twelve empty views. No audio or game files.
        std::ofstream texture(folder / "tex/pixel.tex", std::ios::binary);
        const int fields[]{87, 0, 1, 1, 1, 4, -1};
        texture.write("TRT1", 4).write(reinterpret_cast<const char*>(fields), sizeof fields);
        std::ofstream out(folder / "test.banner", std::ios::binary);
        const auto integer = [&](int v) { out.write(reinterpret_cast<const char*>(&v), sizeof v); };
        out.write("TRV1", 4);
        integer(1); integer(5); out.write("pixel", 5);
        integer(12);
        for (int i = 0; i < 12; ++i) { integer(0); integer(0); }
        for (int i = 0; i < 8; ++i) integer(-1);
        integer(0);
    }
    KillBanner banner;
    Sound sound;
    std::string error;
    const auto refresh = [&] { return banner.init(device.Get(), folder, error); };
    if (!refresh()) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    for (int i = 0; i < 8; ++i) {
        banner.skull(i % 2 == 0);
        banner.prepare("first");
        banner.prepare("second");
        if (!refresh()) return 1;
        while (banner.loading()) std::this_thread::yield();
        banner.show(sound, 1, false, 0, 0);
        if (!banner.error().empty() || banner.inUse() != "test")
            return std::fprintf(stderr, "banner refresh failed: %s\n", banner.error().c_str()), 1;
    }
}
