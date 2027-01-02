#include "engine/render/model.h"
#include "engine/render/model_shader.h"
#include "engine/render/texture_filter.h"
#include "engine/render/shader.h"
#include <tuple>
#include <cstring>
#include <d3dcompiler.h>
#include <stdexcept>

int Model::bone(const char* n) const {
    for (size_t i = 0; i < names.size(); i++)
        if (names[i] == n) return int(i);
    // names in the game ignore case: the Holoflare equip effect asks for "root" on a model whose bone is "Root"
    for (size_t i = 0; i < names.size(); i++)
        if (_stricmp(names[i].c_str(), n) == 0) return int(i);
    return -1;
}

static void c(HRESULT hr) { if (FAILED(hr)) throw std::runtime_error("Direct3D refused a model resource"); }

Model readModel(FileReader& l, ID3D11Device* d, size_t materials) {
    Model m;
    auto bone = [&] {
        Bone o;
        l.copy(&o, 40);
        return o;
    };
    static_assert(sizeof(Bone) == 40);
    const size_t n = l.count(112);
    if (n > kMaxBones) throw std::runtime_error("too many bones");
    for (size_t i = 0; i < n; i++) {
        m.names.push_back(l.text());
        m.parents.push_back(l.one<int>());
        if (m.parents[i] >= int(i)) throw std::runtime_error("bones out of order");
        m.base.push_back(bone());
        Matrix q;
        l.copy(q.data(), 64);
        m.inverse.push_back(q);
    }
    const int nv = l.one<int>(), ni = l.one<int>(), ns = l.one<int>();
    if (nv <= 0 || ni <= 0 || ns < 0 || size_t(nv) * 116 + size_t(ni) * 4 + size_t(ns) * 12 > l.b.size() - l.p)
        throw std::runtime_error("bad model");
    const CD3D11_BUFFER_DESC vb(UINT(nv) * 52, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE),
        seesPlayer(UINT(nv) * 64, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE),
        ib(UINT(ni) * 4, D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE);
    m.smallest = {1e9f, 1e9f, 1e9f};
    m.largest = m.smallest * -1;
    m.boxes.assign(size_t(n), {m.smallest, m.largest});
    for (int i = 0; i < nv; i++) {
        Vec3 p;
        std::memcpy(&p, l.b.data() + l.p + size_t(i) * 52, 12);
        m.smallest = {std::min(m.smallest.x, p.x), std::min(m.smallest.y, p.y), std::min(m.smallest.z, p.z)};
        m.largest = {std::max(m.largest.x, p.x), std::max(m.largest.y, p.y), std::max(m.largest.z, p.z)};
        unsigned char o[4];
        float w[4];
        std::memcpy(o, l.b.data() + l.p + size_t(i) * 52 + 32, 4);
        std::memcpy(w, l.b.data() + l.p + size_t(i) * 52 + 36, 16);
        const size_t most = o[std::max_element(w, w + 4) - w];
        if (most >= m.boxes.size()) continue;
        auto& [low, high] = m.boxes[most];
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    D3D11_SUBRESOURCE_DATA s{l.b.data() + l.p, 0, 0};
    c(d->CreateBuffer(&vb, &s, &m.vb));
    l.p += size_t(nv) * 52;
    s.pSysMem = l.b.data() + l.p;
    c(d->CreateBuffer(&seesPlayer, &s, &m.vb2));
    if (m.names.size() == 1) {
        // boneless piece: uv, tangents and color also in buffers the rigid mesh program fetches
        std::vector<float> uv, tg;
        std::vector<UINT> color;
        for (int i = 0; i < nv; i++) {
            float f[16];
            std::memcpy(f, l.b.data() + l.p + size_t(i) * 64, 64);
            uv.insert(uv.end(), f + 7, f + 15);
            tg.insert(tg.end(), {f[0], f[1], f[2], 0, f[3], f[4], f[5], f[6]});
            UINT q;
            std::memcpy(&q, f + 15, 4);
            color.push_back(q);
        }
        const std::tuple<const void*, size_t, DXGI_FORMAT, UINT> qs[] = {{uv.data(), uv.size() * 4, DXGI_FORMAT_R32G32_FLOAT, 4},
            {tg.data(), tg.size() * 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 2},
            {color.data(), color.size() * 4, DXGI_FORMAT_R8G8B8A8_UNORM, 1}};
        for (int k = 0; k < 3 && nv > 0; k++) {
            const auto& [data, tam, fmt, each] = qs[k];
            const CD3D11_BUFFER_DESC bd(UINT(tam), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
            const D3D11_SUBRESOURCE_DATA sd{data, 0, 0};
            P<ID3D11Buffer> b;
            c(d->CreateBuffer(&bd, &sd, &b));
            const CD3D11_SHADER_RESOURCE_VIEW_DESC vd(b.Get(), fmt, 0, UINT(nv) * each);
            c(d->CreateShaderResourceView(b.Get(), &vd, &m.search[k]));
        }
    }
    l.p += size_t(nv) * 64;
    s.pSysMem = l.b.data() + l.p;
    c(d->CreateBuffer(&ib, &s, &m.ib));
    l.p += size_t(ni) * 4;
    m.sections.resize(ns);
    l.copy(m.sections.data(), size_t(ns) * 12);
    for (auto& q : m.sections)
        if (q.material < 0 || q.material >= int(materials) || q.start < 0 || q.total < 0 || q.start > ni - q.total)
            throw std::runtime_error("bad section");
    return m;
}

SoundEvent readEvent(FileReader& l) {
    SoundEvent e;
    e.name = l.text();
    e.voices.resize(l.count(20));
    for (auto& z : e.voices) {
        z.gain = l.one<float>();
        z.lag = l.one<float>();
        z.centMin = l.one<float>();
        z.centMax = l.one<float>();
        int n = l.one<int>();
        if (n == -1) {
            z.recovery = l.one<float>();
            z.crosses = l.one<float>();
            z.times = l.one<int>();
            if (!(z.recovery > .05f && z.recovery < 3600) || !(z.crosses >= 0 && z.crosses <= z.recovery) || z.times < 0)
                throw std::runtime_error("bad sound loop");
            n = l.one<int>();
        }
        if (n == -2) {
            z.hrtf = true;
            n = l.one<int>();
        }
        if (n < 0 || n > 4096) throw std::runtime_error("bad count");
        z.variations.resize(size_t(n));
        for (auto& s : z.variations) {
            s.channels = l.one<int>();
            s.rate = l.one<int>();
            s.pcm.resize(l.count(2));
            if (s.channels < 1 || s.channels > 2 || s.rate < 8000 || s.rate > 96000)
                throw std::runtime_error("bad sound");
            l.copy(s.pcm.data(), s.pcm.size() * 2);
        }
    }
    e.measureLevels();  // one PCM scan during loading; never on the first shot
    return e;
}

std::vector<SoundEvent> readEvents(FileReader& l) {
    std::vector<SoundEvent> r(l.count(8));
    for (auto& e : r) e = readEvent(l);
    return r;
}

std::vector<P<ID3D11ShaderResourceView>> createTextures(ID3D11Device* d, const std::vector<TextureCpu>& ts) {
    std::vector<P<ID3D11ShaderResourceView>> tex;
    for (const auto& t : ts) {
        const int f = t.format;
        const bool cube = f == 110;
        const auto color = [&](DXGI_FORMAT a, DXGI_FORMAT b) { return t.srgb ? b : a; };
        const DXGI_FORMAT fo = f == 1 ? color(DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB) : f == 3
            ? color(DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB) : f == 7
            ? color(DXGI_FORMAT_BC7_UNORM, DXGI_FORMAT_BC7_UNORM_SRGB) : f == 87 ? color(DXGI_FORMAT_B8G8R8A8_UNORM,
            DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) : f == 4 ? DXGI_FORMAT_BC4_UNORM : f == 6 ? DXGI_FORMAT_BC6H_UF16 : f == 61
            ? DXGI_FORMAT_R8_UNORM : f == 56 ? DXGI_FORMAT_R16_UNORM : f == 10 || cube ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_BC5_UNORM;
        const UINT point = f == 61 ? 1 : f == 56 ? 2 : f == 87 ? 4 : f == 10 || cube ? 8 : 0;
        std::vector<D3D11_SUBRESOURCE_DATA> s;
        for (size_t c6 = 0; c6 < (cube ? 6u : 1u); c6++)
            for (size_t k = 0; k < t.mips.size(); k++) {
                const UINT l = UINT(std::max(1, t.w >> k));
                s.push_back({t.mips[k].data() + c6 * l * l * 8, point ? l * point : (l + 3) / 4 * (f == 1 || f == 4 ? 8 : 16),
                    0});
            }
        const CD3D11_TEXTURE2D_DESC q(fo, UINT(t.w), UINT(t.h), cube ? 6 : 1, UINT(t.mips.size()), D3D11_BIND_SHADER_RESOURCE,
            D3D11_USAGE_IMMUTABLE, 0, 1, 0, cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0);
        P<ID3D11Texture2D> x;
        P<ID3D11ShaderResourceView> r;
        c(d->CreateTexture2D(&q, s.data(), &x));
        c(d->CreateShaderResourceView(x.Get(), nullptr, &r));
        tex.push_back(r);
    }
    return tex;
}

P<ID3DBlob> compileModel(const char* f, const char* target) {
    P<ID3DBlob> b, e;
    if (FAILED(compileShader(kFxModel, std::strlen(kFxModel), f, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &b, &e)))
        throw std::runtime_error(e ? static_cast<char*>(e->GetBufferPointer()) : "shader");
    return b;
}

void Painter::init(ID3D11Device* d) {
    const auto bv = compileModel("vs", "vs_5_0"), bp = compileModel("ps", "ps_5_0");
    c(d->CreateVertexShader(bv->GetBufferPointer(), bv->GetBufferSize(), nullptr, &vs));
    c(d->CreatePixelShader(bp->GetBufferPointer(), bp->GetBufferSize(), nullptr, &ps));
    const D3D11_INPUT_ELEMENT_DESC el[] = {{"P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"N", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"T", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"O", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"K", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    c(d->CreateInputLayout(el, 5, bv->GetBufferPointer(), bv->GetBufferSize(), &il));
    auto dyn = [&](UINT t, auto& o) {
        const CD3D11_BUFFER_DESC q(t, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        c(d->CreateBuffer(&q, nullptr, &o));
    };
    dyn(sizeof(ModelFrame), cb);
    dyn(kMaxBones * 64, co);
    dyn(32, cm);
    CD3D11_SAMPLER_DESC sd(D3D11_DEFAULT);
    filterAsGame(sd);
    sd.AddressU = sd.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    c(d->CreateSamplerState(&sd, &sa));
    CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
    zd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    Paints::addMark(zd);
    c(d->CreateDepthStencilState(&zd, &ds));
    zd.StencilEnable = FALSE;
    CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
    rd.CullMode = D3D11_CULL_NONE;
    c(d->CreateRasterizerState(&rd, &rs));
    originals.init(d);
    const auto rv = compileModel("vsR", "vs_5_0"), rp = compileModel("psR", "ps_5_0");
    c(d->CreateVertexShader(rv->GetBufferPointer(), rv->GetBufferSize(), nullptr, &vsR));
    c(d->CreatePixelShader(rp->GetBufferPointer(), rp->GetBufferSize(), nullptr, &psR));
    CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    c(d->CreateBlendState(&bd, &blR));
    zd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    c(d->CreateDepthStencilState(&zd, &dsR));
}

void Painter::climb(ID3D11DeviceContext* x, ID3D11Buffer* b, const void* p, size_t n) const {
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(x->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, p, n);
        x->Unmap(b, 0);
    }
}

void Painter::bind(ID3D11DeviceContext* x) const {
    ID3D11Buffer* cbs[] = {cb.Get(), co.Get(), cm.Get()};
    x->VSSetConstantBuffers(0, 3, cbs);
    x->PSSetConstantBuffers(0, 3, cbs);
    x->RSSetState(rs.Get());
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x->PSSetSamplers(0, 1, sa.GetAddressOf());
}

void Painter::models(ID3D11DeviceContext* x) const {
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    x->OMSetDepthStencilState(ds.Get(), originals.mark);
    x->IASetInputLayout(il.Get());
    x->VSSetShader(vs.Get(), nullptr, 0);
    x->PSSetShader(ps.Get(), nullptr, 0);
}

void Painter::highlight(ID3D11DeviceContext* x, const Model& m, const BoneMatrices& os,
    const std::vector<MaterialCpu>& mat) const {
    climb(x, co.Get(), os.data(), sizeof os);
    bind(x);
    models(x);
    x->OMSetBlendState(blR.Get(), nullptr, ~0u);
    x->OMSetDepthStencilState(dsR.Get(), 0);
    x->VSSetShader(vsR.Get(), nullptr, 0);
    x->PSSetShader(psR.Get(), nullptr, 0);
    const UINT st[] = {52, 64}, of[] = {0, 0};
    ID3D11Buffer* b[] = {m.vb.Get(), m.vb2.Get()};
    x->IASetVertexBuffers(0, 2, b, st, of);
    x->IASetIndexBuffer(m.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    for (const auto& s : m.sections)
        if (const int md = mat[size_t(s.material)].mode; md && md != 3) x->DrawIndexed(UINT(s.total), UINT(s.start), 0);
    models(x);
}

void Painter::priorities(const Model& m, const std::vector<MaterialCpu>& mat, const std::vector<Paint>& pin,
    const std::vector<int>* swap, std::map<int, bool>& out) {
    for (const auto& s : m.sections) {
        const int k = swap ? (*swap)[size_t(s.material)] : s.material;
        if (k < 0 || !mat[size_t(k)].mode || size_t(k) >= pin.size()) continue;
        if (const Paint& p = pin[size_t(k)]; p.exists && p.blend > 1) out[p.priority] |= p.bends();
    }
}

void Painter::draw(ID3D11DeviceContext* x, const Model& m, const BoneMatrices& os, const std::vector<MaterialCpu>& mat,
    const std::vector<P<ID3D11ShaderResourceView>>& tex, const std::vector<Paint>& pin, const Matrix& root, bool translucent,
    const std::vector<int>* swap, const int* priority) {
    auto which = [&](const SectionCpu& s) { return swap ? (*swap)[size_t(s.material)] : s.material; };
    auto original = [&](int k) { return size_t(k) < pin.size() && pin[size_t(k)].exists; };
    auto turn = [&](const SectionCpu& s) {
        return which(s) >= 0 /* -1: piece hidden now */ && mat[size_t(which(s))].mode
            && (original(which(s)) && pin[size_t(which(s))].blend > 1) == translucent
            && (!priority || pin[size_t(which(s))].priority == *priority);
    };
    if (std::none_of(m.sections.begin(), m.sections.end(), turn)) return;
    const UINT st[] = {52, 64}, of[] = {0, 0};
    ID3D11Buffer* b[] = {m.vb.Get(), m.vb2.Get()};
    x->IASetVertexBuffers(0, 2, b, st, of);
    x->IASetIndexBuffer(m.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);  // smoke and sprites, drawn in between, use strips
    bool ours = false, itsOwn = false, used = false;
    for (const auto& s : m.sections) {
        if (!turn(s)) continue;
        static const int onlyThis = [] {
            char v[8]{};
            size_t n = 0;
            return getenv_s(&n, v, "VAL_PIECE") == 0 && n ? std::atoi(v) : -1;
        }();
        if (onlyThis >= 0 && onlyThis < 1000 ? s.material != onlyThis : onlyThis >= 1000 && s.material == onlyThis - 1000)
            continue;  /* study: draws only one material or, from 1000 on, all but one */
        const MaterialCpu& a = mat[size_t(which(s))];
        if (original(which(s)) && pin[size_t(which(s))].rigid) {
            const Paint& q = pin[size_t(which(s))];
            if (!m.search[0]) continue;
            originals.piece(x, os, m.names.size(), os[0], m.smallest, m.largest);
            originals.bind(x, q);
            ID3D11ShaderResourceView* bu[] = {m.search[0].Get(), m.search[1].Get(), m.search[2].Get()};
            originals.rigid(x, q, bu);
            used = true;
            ours = itsOwn = false;
            x->DrawIndexed(UINT(s.total), UINT(s.start), 0);
            continue;
        }
        if (original(which(s))) {
            if (!itsOwn) {
                originals.piece(x, os, m.names.size(), root, m.smallest, m.largest);
                itsOwn = true;
            }
            originals.bind(x, pin[size_t(which(s))]);
            used = true;
            ours = false;
            x->DrawIndexed(UINT(s.total), UINT(s.start), 0);
            continue;
        }
        if (!ours) {
            climb(x, co.Get(), os.data(), sizeof os);
            bind(x);
            models(x);
            ours = true;
        }
        const float k[8] = {a.tint[0], a.tint[1], a.tint[2], (a.options & 64) ? -1.f : (a.options & 32)
            && a.color2 >= 0 ? 1.f : 0.f, float(a.color >= 0), float(a.normal >= 0), a.mra < 0 ? 0.f : (a.options & 32) ? 2.f
            : 1.f, a.mode == 2 ? 1.f : 0.f};
        climb(x, cm.Get(), k, sizeof k);
        auto t = [&](int k2) { return k2 >= 0 ? tex[size_t(k2)].Get() : nullptr; };
        ID3D11ShaderResourceView* r[] = {t(a.color), t(a.normal), t(a.mra), t(a.color2)};
        x->PSSetShaderResources(0, 4, r);
        x->DrawIndexed(UINT(s.total), UINT(s.start), 0);
    }
    if (used) {
        bind(x);
        models(x);
    }
}
