// The pictures of the Collection. Only CPU file reading and decoding run in the background.
#pragma once
#include "app/game_hud/hud_art.h"
#include "app/menu/skin_picture_work.h"
#include "app/menu/skin_picture_layout.h"
#include <filesystem>
#include <future>
#include <list>
#include <map>
#include <string>
#include <vector>

class SkinPictures {
public:
    static constexpr const char* kVersion = "TRI1";
    void init(ID3D11Device* d, const std::filesystem::path& folder);
    static std::filesystem::path file(const std::filesystem::path& folder, const std::string& weapon);
    // These are called between frames, before any ImGui draw commands are built.
    void beginFrame(bool active);
    void invalidate(const std::string& weapon);
    // color: the path of the color of the skin, empty for the common look. Null until ready.
    const HudImage* of(const std::string& weapon, const std::string& color);
    const HudImage* square(const std::string& weapon, const std::string& color);
    static constexpr const char* kWallpapers = "Wallpapers";
    const HudImage* wallpaper(const std::string& color);

private:
    struct Info {
        int format = 0, w = 0, h = 0, bytes = 0;
        long long from = 0;
    };
    struct Entry : Info {
        bool read = false;
        HudImage image;
        size_t resident = 0;
        unsigned long long lastFrame = 0;
        std::list<Entry*>::iterator at{};
        void discard() { image = {}; read = false; }
    };
    struct Weapon {
        long long start = 0;
        unsigned long long revision = 0;
        bool indexed = false;
        std::map<std::string, Entry> entries;
    };
    struct Result {
        std::string weapon, name;
        unsigned long long revision = 0;
        bool index = false;
        Weapon catalog;
        TextureCpu texture{};
    };
    using Cache = SkinPictureResidency<Entry>;
    Cache icons_, wallpapers_;
    static constexpr size_t kBudget = 128u << 20;
    static size_t capacity(const std::string& weapon) { return weapon == kWallpapers ? 4 : 128; }
    Cache& cache(const std::string& weapon) { return weapon == kWallpapers ? wallpapers_ : icons_; }
    static Weapon readIndex(const std::filesystem::path& path);
    static TextureCpu decode(const std::filesystem::path& path, long long start, const Info& e);
    const HudImage* find(const std::string& weapon, const std::string& name);
    P<ID3D11Device> d_;
    std::filesystem::path folder_;
    std::map<std::string, Weapon> weapons_;
    unsigned long long revision_ = 0, frame_ = 0;
    bool active_ = false;
    SkinPictureWork<Result> work_; // last member: its worker is joined before other members are destroyed
};
