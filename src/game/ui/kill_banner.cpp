#include "game/ui/kill_banner.h"
#include "game/ui/kill_banner_shader.h"
#include "engine/assets/data_names.h"
#include "engine/core/file_reader.h"
#include "engine/render/shader.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <d3dcompiler.h>
#include <fstream>

struct Constants { float m[4], t[4], uv[4], color[4], mat[4], ex[4], who[4]; };
static void c(HRESULT h) { if (FAILED(h)) throw std::runtime_error("kill banner graphics"); }

static FileReader open(const std::filesystem::path& p, const char* mark) {
    FileReader l;
    if (!readWhole(p, l.b)) throw std::runtime_error("missing " + p.filename().string());
    char m[4];
    l.copy(m, 4);
    if (std::memcmp(m, mark, 4)) throw std::runtime_error("bad file " + p.filename().string());
    return l;
}

bool KillBanner::init(ID3D11Device* d, const std::filesystem::path& folder, std::string& error) {
    try {
        // A list refresh can overlap an earlier prepare(). Its workers still read
        // the folder and device. Avoid rewriting them when only the list changed.
        if (d_ != d || folder_ != folder) {
            for (auto& p : allReady_) p.second.wait();
            d_ = d;
            folder_ = folder;
        }
        list_.clear();
        std::ifstream f((folder / L"list.txt").c_str());
        if (!f) throw std::runtime_error("missing banner list");
        for (std::string l; std::getline(f, l);) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            std::vector<std::string> p;
            for (size_t i = 0; i <= l.size();) {
                const size_t e = std::min(l.find('\t', i), l.size());
                p.push_back(l.substr(i, e - i));
                i = e + 1;
            }
            if (p.size() < 3) continue;
            list_[p[0].substr(p[0].rfind('/') + 1)] = {p[1] == names::kKill ? 1 : p[1] == names::kState ? 2 : 0,
                {p.begin() + 2, p.end()}};
        }
        auto compile = [](const char* name, const char* target) {
            P<ID3DBlob> b, e;
            if (FAILED(compileShader(kFx, std::strlen(kFx), name, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, &b, &e)))
                throw std::runtime_error(e ? static_cast<char*>(e->GetBufferPointer()) : "shader");
            return b;
        };
        const auto bv = compile("vs", "vs_5_0"), bp = compile("ps", "ps_5_0"), bm = compile("psM", "ps_5_0");
        c(d->CreatePixelShader(bp->GetBufferPointer(), bp->GetBufferSize(), nullptr, &ps_));
        c(d->CreatePixelShader(bm->GetBufferPointer(), bm->GetBufferSize(), nullptr, &psM_));
        const CD3D11_BUFFER_DESC q(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        c(d->CreateBuffer(&q, nullptr, &cb_));
        CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
        auto& r = bd.RenderTarget[0];
        r.BlendEnable = TRUE;
        r.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        r.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        r.SrcBlendAlpha = D3D11_BLEND_ONE;
        r.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        c(d->CreateBlendState(&bd, &blend_));
        CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
        zd.DepthEnable = FALSE;
        c(d->CreateDepthStencilState(&zd, &ds_));
        CD3D11_RASTERIZER_DESC rd(D3D11_DEFAULT);
        rd.CullMode = D3D11_CULL_NONE;
        c(d->CreateRasterizerState(&rd, &rs_));
        CD3D11_SAMPLER_DESC sd(D3D11_DEFAULT);
        sd.AddressU = sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        c(d->CreateSamplerState(&sd, &sa_));
        c(d->CreateVertexShader(bv->GetBufferPointer(), bv->GetBufferSize(), nullptr, &vs_));
        return true;
    } catch (const std::exception& e) {
        error = error_ = e.what();
        vs_.Reset();
        return false;
    }
}

void KillBanner::skull(bool yes) {
    if (yes == skull_) return;
    for (auto& p : allReady_) p.second.wait();
    skull_ = yes;
    allReady_.clear();
    {
        const CheckedLock g(gate_);
        texs_.clear();
    }
    screen_.reset();
    view_ = nullptr;
    if (isReady()) {
        const std::string color = color_;
        prepare(color);
    }
}

std::shared_ptr<KillBanner::Tex> KillBanner::texture(const std::string& name) {
    {
        const CheckedLock g(gate_);
        if (auto t = texs_[name].lock()) return t;
    }
    FileReader l = open(folder_ / L"tex" / (skull_ && std::filesystem::exists(folder_ / L"tex" / (name + ".mature.tex"))
        ? name + ".mature.tex" : name + ".tex"), "TRT1");
    std::vector<TextureCpu> ts(1);
    TextureCpu& t = ts[0];
    t.format = l.one<int>();
    t.srgb = l.one<int>();
    t.w = l.one<int>();
    t.h = l.one<int>();
    t.mips.resize(l.count(4));
    if (t.w <= 0 || t.h <= 0 || t.w > 8192 || t.h > 8192 || t.mips.empty())
        throw std::runtime_error("bad texture " + name);
    for (size_t k = 0; k < t.mips.size(); k++) {
        auto& m = t.mips[k];
        m.resize(l.count(1));
        l.copy(m.data(), m.size());
        const size_t w = size_t(std::max(1, t.w >> k)), h = size_t(std::max(1, t.h >> k)), p = t.format == 61 ? 1 : t.format == 87
            ? 4 : t.format == 10 ? 8 : 0;
        if (m.size() < (p ? w * h * p : (w + 3) / 4 * ((h + 3) / 4) * (t.format == 1 || t.format == 4 ? 8 : 16)))
            throw std::runtime_error("bad texture " + name);
    }
    auto r = std::make_shared<Tex>();
    r->v = createTextures(d_, ts)[0];
    constexpr std::string_view kPortrait = "Portrait_";
    if (name.starts_with(kPortrait)) {
        const auto color = std::strtoul(name.c_str() + kPortrait.size(), nullptr, 16);
        r->portrait = true;
        for (int k = 0; k < 3; k++) r->tint[k] = std::pow(float(color >> (16 - 8 * k) & 255) / 255, 2.2f);
    }
    const CheckedLock g(gate_);
    texs_[name] = r;
    return r;
}

std::shared_ptr<SoundEvent> KillBanner::sound(const std::string& name) {
    {
        const CheckedLock g(gate_);
        if (auto i = sounds_.find(name); i != sounds_.end()) return i->second;
    }
    FileReader l = open(folder_ / L"sound" / (name + ".sound"), "TRS1");
    auto e = readEvents(l);
    if (e.size() != 1) throw std::runtime_error("bad sound " + name);
    auto r = std::make_shared<SoundEvent>(std::move(e[0]));
    const CheckedLock g(gate_);
    return sounds_.emplace(name, r).first->second;
}

std::shared_ptr<KillBanner::Collection> KillBanner::read(const std::string& name) {
    FileReader l = open(folder_ / (name + ".banner"), "TRV1");
    auto r = std::make_shared<Collection>();
    r->tex.resize(l.count(4));
    for (auto& t : r->tex) t = texture(l.text());
    const int nt = int(r->tex.size());
    const auto tex = [&] {
        const int t = l.one<int>();
        if (t < -1 || t >= nt) throw std::runtime_error("bad banner " + name);
        return t;
    };
    r->v.resize(l.count(8));
    if (r->v.size() != 12) throw std::runtime_error("bad banner " + name);
    for (View& v : r->v) {
        v.lasts = l.one<float>();
        v.f.resize(l.count(24));
        for (Sheet& f : v.f) {
            f.tex = tex();
            f.dissolve = tex();
            f.cover = tex();
            f.ini = l.one<float>();
            f.fps = l.one<float>();
            f.q.resize(l.count(20));
            for (Frame& q : f.q) {
                q.tex = tex();
                l.copy(q.uv, 16);
            }
            f.k.resize(l.count(sizeof(Instant)));
            if (f.k.empty() || (f.tex < 0 && f.q.empty()) || (f.dissolve < 0) != (f.cover < 0))
                throw std::runtime_error("bad banner " + name);
            l.copy(f.k.data(), f.k.size() * sizeof(Instant));
        }
    }
    int ids[8];
    for (int& i : ids) i = l.one<int>();
    r->sounds.resize(l.count(4));
    for (auto& s : r->sounds) s = sound(l.text());
    for (int i : ids)
        if (i < -1 || i >= int(r->sounds.size())) throw std::runtime_error("bad banner " + name);
    r->shows = ids[0];
    std::copy(ids + 2, ids + 8, r->head);
    return r;
}

void KillBanner::prepare(const std::string& color) {
    if (!isReady() || (color == color_ && !allReady_.empty())) return;
    color_ = color;
    for (auto i = allReady_.begin(); i != allReady_.end(); ++i)
        if (i->first == color) {
            std::rotate(i, i + 1, allReady_.end());
            return;
        }
    const auto i = list_.find(color);
    Set n;
    if (i != list_.end()) {
        n.mode = i->second.first;
        n.names = i->second.second;
    } else n.names = {"KillBannerData_Base"};
    allReady_.emplace_back(color, std::async(std::launch::async, [this, n] {
        auto r = std::make_shared<Set>(n);
        try {
            std::map<std::string, std::shared_ptr<Collection>> already;
            for (const auto& q : r->names) {
                auto& x = already[q];
                if (!x) x = read(q);
                r->c.push_back(x);
            }
        } catch (const std::exception& e) {
            r->error = e.what();
            r->c.clear();
        }
        return r;
    }).share());
    for (size_t k = 0; allReady_.size() > 4 && k + 1 < allReady_.size();)
        if (allReady_[k].second.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            allReady_.erase(allReady_.begin() + std::ptrdiff_t(k));
        else
            k++;  // keeps the last four: swapping weapons does not read again
}

bool KillBanner::loading() const {
    return !allReady_.empty() && allReady_.back().second.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

std::shared_ptr<KillBanner::Set> KillBanner::current() const {
    return allReady_.empty() || loading() ? nullptr : allReady_.back().second.get();
}

// ORA (1) and Popmonz (2): the one of the variant on the weapon
int KillBanner::which(const Set& k, const Request& p) {
    const int n = int(k.c.size());
    return k.mode ? std::max(0, p.state) % n : 0;
}

void KillBanner::begin(const std::shared_ptr<Set>& k, const Request& p) {
    const size_t i = size_t(which(*k, p));
    screen_ = k->c[i];
    name_ = k->names[i];
    view_ = &screen_->v[size_t(std::clamp(p.turn, 1, 6) - 1 + (p.head ? 6 : 0))];
    t0_ = p.t;
    wait_.t = -1;
}

bool KillBanner::show(Sound& sound, int turn, bool head, int state, double now, const P<ID3D11ShaderResourceView>& victim) {
    if (!isReady()) return false;
    victim_ = victim;
    const Request p{turn, head, state, now};
    const auto k = current();
    if (!k) {
        wait_ = p;
        return false;
    }
    if (k->c.empty()) {
        error_ = k->error;
        return false;
    }
    begin(k, p);
    if (screen_->shows >= 0) sound.play(*screen_->sounds[size_t(screen_->shows)]);
    const int s = head ? screen_->head[std::clamp(turn, 1, 6) - 1] : -1;
    if (s >= 0) sound.play(*screen_->sounds[size_t(s)]);
    return s >= 0;
}

void KillBanner::draw(ID3D11DeviceContext* x, float width, float height, double now) {
    if (wait_.t >= 0) {
        // the kill arrived before the read finished
        if (now - wait_.t > 1) wait_.t = -1;
        else if (const auto k = current()) {
            if (k->c.empty()) {
                error_ = k->error;
                wait_.t = -1;
            } else begin(k, wait_);
        }
    }
    if (!view_) return;
    const float t = float(now - t0_);
    if (t >= view_->lasts) {
        view_ = nullptr;
        screen_ = nullptr;
        return;
    }
    // the game's panel stays in the middle, at 80% of the height, on a screen designed for 1080 lines
    const float e = height / 1080, cx = width * .5f, cy = height * .8f;
    const D3D11_VIEWPORT vp{0, 0, width, height, 0, 1};
    x->RSSetViewports(1, &vp);
    x->RSSetState(rs_.Get());
    x->OMSetBlendState(blend_.Get(), nullptr, ~0u);
    x->OMSetDepthStencilState(ds_.Get(), 0);
    x->IASetInputLayout(nullptr);
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    x->VSSetShader(vs_.Get(), nullptr, 0);
    x->VSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    x->PSSetConstantBuffers(0, 1, cb_.GetAddressOf());
    x->PSSetSamplers(0, 1, sa_.GetAddressOf());
    for (const Sheet& f : view_->f) {
        if (t < f.k[0].t) continue;
        int tx = f.tex;
        const float whole[4]{0, 0, 1, 1}, *uv = whole;
        if (!f.q.empty()) {
            const int n = int(std::floor((t - f.ini) * f.fps + 1e-3f)) - 1;
            if (n < 0) continue;
            const Frame& q = f.q[size_t(std::min(n, int(f.q.size()) - 1))];
            tx = q.tex;
            uv = q.uv;
        }
        if (tx < 0) continue;
        const auto b = std::upper_bound(f.k.begin(), f.k.end(), t, [](float a, const Instant& i) { return a < i.t; });
        const Instant &p = *(b - 1), &q = b == f.k.end() ? p : *b;
        const float u = q.t > p.t ? (t - p.t) / (q.t - p.t) : 0;
        float v[16];
        for (int i = 0; i < 16; i++) v[i] = p.v[i] + (q.v[i] - p.v[i]) * u;
        if (v[9] * v[15] < .001f) continue;
        const Tex& image = *screen_->tex[size_t(tx)];
        const bool agent = image.portrait && victim_;
        const Constants k{{v[0] * e, v[1] * e, v[2] * e, v[3] * e}, {v[4] * e + cx, v[5] * e + cy, 2 / width, 2 / height},
            {uv[0], uv[1], uv[2], uv[3]}, {v[6], v[7], v[8], v[9]}, {v[11], v[12], v[13], v[14]}, {v[10], v[15], 0, 0}, {image.tint[0], image.tint[1], image.tint[2], agent ? 1.f : 0}};
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(x->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
        std::memcpy(m.pData, &k, sizeof k);
        x->Unmap(cb_.Get(), 0);
        ID3D11ShaderResourceView* s[3]{agent ? victim_.Get() : image.v.Get(), f.dissolve < 0 ? nullptr
            : screen_->tex[size_t(f.dissolve)]->v.Get(), f.cover < 0 ? nullptr : screen_->tex[size_t(f.cover)]->v.Get()};
        x->PSSetShaderResources(0, 3, s);
        x->PSSetShader(f.dissolve < 0 ? ps_.Get() : psM_.Get(), nullptr, 0);
        x->Draw(4, 0);
    }
    ID3D11ShaderResourceView* nothing[3]{};
    x->PSSetShaderResources(0, 3, nothing);
}
