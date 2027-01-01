// Kill banner: the animated panel shown on every kill, with the drawings, animation and sounds of the skin's collection.
// Everything comes from the installed game, already computed (format in tools/extractor, KillBanners).
#pragma once
#include "engine/render/model.h"
#include "engine/audio/sound.h"
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include "engine/core/checked_mutex.h"

class KillBanner {
public:
    bool init(ID3D11Device* d, const std::filesystem::path& folder, std::string& error);
    bool isReady() const { return vs_ != nullptr; }
    bool knows(const std::string& color) const { return color.empty() || list_.contains(color); }
    // reads the banner of the skin in use in the background. color: name of the skin color; empty, the common banner
    void prepare(const std::string& color);
    void skull(bool yes);  // uncensored drawing, when the game has one: the skull of the common banner
    bool loading() const;
    // One kill: starts from zero, over whatever is on screen. turn: kill number in the round; state: the variant on the weapon (ORA, Popmonz).
    // True when the collection has its own headshot sound, which was then played in place of the common one.
    // victim: portrait of the agent of who died, for the banner that shows it (Phaseguard).
    bool show(Sound& sound, int turn, bool head, int state, double now, const P<ID3D11ShaderResourceView>& victim = {});
    void draw(ID3D11DeviceContext* x, float width, float height, double now);
    const std::string& error() const { return error_; }
    std::string inUse() const { return name_; }
private:
    struct Tex {
        P<ID3D11ShaderResourceView> v;
        bool portrait = false;  // ready for one agent; with another one, the shader makes it in this color
        float tint[3]{};
    };

    struct Frame {
        int tex = -1;
        float uv[4]{0, 0, 1, 1};
    };

    // matrix of the unit rectangle (6), color (4), how much has dissolved, place inside the material (4), material opacity
    struct Instant { float t, v[16]; };

    struct Sheet {
        int tex = -1, dissolve = -1, cover = -1;
        float ini = 0, fps = 0;
        std::vector<Frame> q;
        std::vector<Instant> k;
    };

    struct View {
        float lasts = 0;
        std::vector<Sheet> f;
    };

    struct Collection {
        std::vector<std::shared_ptr<Tex>> tex;
        std::vector<View> v;
        int shows = -1, head[6]{-1, -1, -1, -1, -1, -1};
        std::vector<std::shared_ptr<SoundEvent>> sounds;
    };

    // mode: 0 a single banner, 1 one per kill count (ORA), 2 one per roll (Popmonz)
    struct Set {
        int mode = 0;
        std::vector<std::string> names;
        std::vector<std::shared_ptr<Collection>> c;
        std::string error;
    };

    std::shared_ptr<Collection> read(const std::string& name);
    std::shared_ptr<Tex> texture(const std::string& name);
    std::shared_ptr<SoundEvent> sound(const std::string& name);
    ID3D11Device* d_ = nullptr;
    std::filesystem::path folder_;
    std::map<std::string, std::pair<int, std::vector<std::string>>> list_;
    std::string color_, error_, name_;
    bool skull_ = true;
    CheckedMutex gate_;
    std::map<std::string, std::weak_ptr<Tex>> texs_ VAL_GUARDED_BY(gate_);
    std::map<std::string, std::shared_ptr<SoundEvent>> sounds_ VAL_GUARDED_BY(gate_);  // the sounds stay: they may be playing when the collection leaves
    std::vector<std::pair<std::string, std::shared_future<std::shared_ptr<Set>>>> allReady_;

    struct Request {
        int turn = 0;
        bool head = false;
        int state = 0;
        double t = -1;
    } wait_;

    P<ID3D11ShaderResourceView> victim_;
    std::shared_ptr<Collection> screen_;
    const View* view_ = nullptr;
    double t0_ = 0;
    std::shared_ptr<Set> current() const;
    void begin(const std::shared_ptr<Set>& c, const Request& p);
    static int which(const Set& c, const Request& p);
    P<ID3D11VertexShader> vs_;
    P<ID3D11PixelShader> ps_, psM_;
    P<ID3D11Buffer> cb_;
    P<ID3D11BlendState> blend_;
    P<ID3D11DepthStencilState> ds_;
    P<ID3D11RasterizerState> rs_;
    P<ID3D11SamplerState> sa_;
};
