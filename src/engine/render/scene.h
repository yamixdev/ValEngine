// Draws a loaded map: grouped instances, only what the camera can see, and sun shadow.
#pragma once
#include "engine/assets/map_file.h"
#include "engine/render/occlusion.h"
#include "engine/render/renderer.h"
#include "engine/render/scene_cache.h"
#include <map>

class Scene {
public:
    // Device-only initialization on a loader thread. Consumes materials and section lists from m.
    bool init(ID3D11Device* d, MapCpu& m, std::string& error);
    void draw(Renderer& v, const Camera& cam, const Light& light);
    ID3D11ShaderResourceView* reflection() const { return srvR_.Get(); }
    static float study();  // VAL_VIEW; 1 to 9 show raw data, without the tone curve
    int visiblePieces = 0, calls = 0;
    // How a piece of the parts of the map that move or break is now, from where it was loaded: higher, turned around a line, gone, or
    // glowing with another color.
    using Change = SceneChange;
    void changePiece(Renderer& v, int piece, const Change& now);
private:
    template <class T> using P = Microsoft::WRL::ComPtr<T>;

    struct Mesh {
        P<ID3D11Buffer> v, i;
        Vec3 center, half;
        float radius = 0;
        std::vector<SectionCpu> s;
    };

    struct Group {
        int mesh, section, material, light, shadow;
        std::vector<uint32_t> pieces;
    };

    struct PieceGpu {
        float m[12], light[20];
        int colors, texture, x, glow;  // glow: of the piece instead of its materials, 0 to 10 in 10 bits each; 0: none
    };

    struct Piece {
        Vec3 center;
        float radius;
        bool gone = false, castsShadow = false;
    };

    struct Moving {
        PieceGpu loaded;
        Vec3 center;
        TurnedBox box;
        Change now;
    };

    // Depth: only the solid part of the scene, so that what ends up covered costs no light
    enum class Pass { Shadow, Depth, Color };
    void findVisible(const float vp[16], const Camera& cam, float width);
    bool drawGroups(Renderer& v, const std::vector<Group>& gs, Pass pass);
    void makeShadow(Renderer& v);
    std::vector<Mesh> meshes_;
    std::vector<Piece> pieces_;
    std::map<int, Moving> moving_;  // of the parts of the map
    std::vector<TurnedBox> boxes_;  // of each piece
    Occlusion occlusion_;
    SceneVisibilityKey seenFrom_;
    struct Slice {
        const Group* g;
        UINT ini, n;
    };
    std::vector<Slice> slices_;  // CPU scratch only; each pass uploads its own instance data
    std::vector<Group> opaque_, transp_, sky_, effects_;
    std::vector<P<ID3D11ShaderResourceView>> tex_;
    std::vector<MaterialCpu> mat_;
    P<ID3D11VertexShader> vs_, vsS_, vsC_, vsE_;
    P<ID3D11PixelShader> ps_, psS_, psC_, psE_;
    P<ID3D11InputLayout> il_;
    P<ID3D11Buffer> cb_, inst_, place_;
    std::vector<P<ID3D11Buffer>> matCb_;
    std::vector<char> visible_;
    P<ID3D11SamplerState> sa_, sc_, sl_;
    P<ID3D11BlendState> blend_, added_;
    P<ID3D11DepthStencilState> writes_, reads_, shadowDs_;
    P<ID3D11RasterizerState> rs_, rsS_;
    P<ID3D11DepthStencilView> dsS_;
    P<ID3D11ShaderResourceView> srvS_, srvP_, srvC_, srvR_;
    float vpS_[16]{};
    Vec3 sun_, sunColor_, indirect_, mn_, mx_;
    float fog_[12]{};
    bool shadowReady_ = false;
};
