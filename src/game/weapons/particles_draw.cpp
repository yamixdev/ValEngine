// Drawing of the particles: sprites, trails, beams and models.
#include "game/weapons/effects_internal.h"
#include "engine/render/ball_paint.h"
#include "engine/render/renderer.h"

#include <fstream>
#include <map>
#include <set>

// Smallest rotation that takes the X axis to a direction.
static Matrix layDown(const Vec3& d) {
    Quat q{0, 0, 0, 1 + d.x};
    if (q.w < 1e-4f) q = {0, 0, 1, 0};
    else {
        const Vec3 c = cross({1, 0, 0}, d);
        q = {c.x, c.y, c.z, q.w};
    }
    return matrix({normal(q), {}, {1, 1, 1}});
}

static constexpr Matrix kAcross{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// Models that turn to the camera: X towards it, locked to an axis or lying along the velocity, with the side the effect asks for
// facing front.
static Matrix face(const FxEmitter& e, const Camera& cam, const Vec3& pos, const Vec3& vel, const Matrix& m, float spin) {
    const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
    const Vec3 forward{cy * cp, sy * cp, sp}, high{-cy * sp, -sy * sp, cp}, d = e.facesDirection ? forward * -1
        : unit(cam.eye - pos);
    Vec3 x = d, y, z;
    const int k = e.faces;
    bool side = false;
    float s = 1;
    Vec3 wanted = high;
    if (k == 0 || k == 20 || k == 21) {
        Matrix r = layDown(d);
        if (k == 21 || (k == 0 && e.spinsOnAxis)) r = matrix({rotate(spin / kDegree, 0, 0), {}, {1, 1, 1}}) * r;
        return r;
    }
    if (k >= 1 && k <= 4) {
        s = k == 2 || k == 4 ? -1.f : 1.f;
        side = k >= 3;
    } else {
        const int t = e.axisLock ? e.axisLock - 1 : 0;
        const Vec3 anchored = unit(direction({t % 3 == 0 ? 1.f : 0.f, t % 3 == 1 ? 1.f : 0.f, t % 3 == 2 ? 1.f : 0.f}, m))
            * (t > 2 ? -1.f : 1.f);
        wanted = d;
        if (k == 22) {
            z = e.axisLock ? anchored : Vec3{0, 0, 1};
            y = unit(cross(z, d));
            x = cross(y, z);
            return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1};
        }
        if (k >= 9) {
            if (size(vel) < 1e-3f) return layDown(d);
            x = unit(vel);
        } else x = anchored;
        const int j = (k - 5) % 4;
        s = j & 1 ? -1.f : 1.f;
        side = j >= 2;
    }
    if (side) {
        z = unit(cross(x, wanted * s));
        y = cross(z, x);
    } else {
        y = unit(cross(wanted * s, x));
        z = cross(x, y);
    }
    return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, 0, 0, 0, 1};
}

void Particles::warm(ID3D11DeviceContext* x, Paints& pi) {
    if (unseen_.empty()) return;
    using Clock = std::chrono::steady_clock;
    const auto from = Clock::now();
    const float c[16][4]{};
    pi.released(x);
    pi.sheet(x, c, sizeof c);
    pi.mesh(x, 1, 1);
    while (!unseen_.empty() && Clock::now() - from < std::chrono::microseconds(1500)) {
        const Unseen u = std::move(unseen_.back());
        unseen_.pop_back();
        if (u.model && (!u.model->vb || size_t(u.part) >= u.model->parts.size())) continue;
        pi.bind(x, *u.paint, !u.model);
        const UINT st[2] = {u.model ? 76u : u.ribbon ? 96u : 8u, u.model ? 128u : 80u}, of[2] = {0, 0};
        ID3D11Buffer* b[2] = {u.model ? u.model->vb.Get() : u.ribbon ? nothing_.Get() : corner_.Get(), nothing_.Get()};
        x->IASetVertexBuffers(0, u.ribbon ? 1 : 2, b, st, of);
        x->IASetPrimitiveTopology(u.model ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        if (u.model) {
            const auto& q = u.model->parts[size_t(u.part)];
            x->IASetIndexBuffer(u.model->ib.Get(), DXGI_FORMAT_R32_UINT, 0);
            x->DrawIndexedInstanced(UINT(std::min(q.total, 3)), 1, UINT(q.start), 0, 0);
        } else if (u.ribbon) x->Draw(4, 0);
        else x->DrawInstanced(4, 1, 0, 0);
    }
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    x->RSSetState(nullptr);
}

// Study: VAL_FX_LOG is a file that lists what is drawn, once for each count of particles; VAL_FX_HIDE takes out what has that text
// in its name (action|effect|emitter#number); with a "!" before it, draws only those.
template <class A> static bool study(const A& i, const FxEmitter& e, size_t total) {
    static const auto read = [](const char* n) {
        char t[512]{};
        size_t k = 0;
        getenv_s(&k, t, n);
        return std::string(t);
    };
    static const std::string log = read("VAL_FX_LOG"), hide = read("VAL_FX_HIDE");
    if (log.empty() && hide.empty()) return false;
    const std::string name = i.place->action + "|" + i.e->systems[size_t(i.place->system)].name + "|" + e.name + "#"
        + std::to_string(&e - i.e->systems[size_t(i.place->system)].emitters.data()) + "|";
    if (!log.empty()) {
        static std::ofstream f(log);
        static std::map<const FxEmitter*, size_t> last;
        if (last[&e] != total) {
            last[&e] = total;
            f << name << "|" << i.place->point << "|" << total << std::endl;
        }
    }
    if (hide.empty()) return false;
    const bool only = hide[0] == '!';
    return (name.find(hide.substr(only)) != std::string::npos) != only;
}

// Before everything transparent, as the game does with what is painted on the scene.
void Particles::paintBalls(Renderer& v, const Camera& cam) const {
    if (!balls_) return;
    std::vector<std::pair<int, BallPaint::Ball>> all;
    for (const Alive& i : living_) {
        if (i.hidden) continue;
        const auto& es = i.e->systems[size_t(i.place->system)].emitters;
        for (size_t k = 0; k < es.size(); k++) {
            if (es[k].ballEdge <= 0 || es[k].parts.empty() || study(i, es[k], i.at[k].ps.size())) continue;
            for (const P1& p : i.at[k].ps)
                all.push_back({(*i.pin)[size_t(es[k].parts[0])].priority, {es[k].local ? transformPoint(p.pos, i.m) : p.pos, p.din[0], es[k].ballEdge,
                    {p.color[0], p.color[1], p.color[2], p.color[3]}}});
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [priority, ball] : all)
        if (ball.radius > 0 && ball.color[3] > 0) balls_->draw(v, cam, ball);
}

void Particles::draw(Renderer& v0, Paints& pi, const Camera& cam, const std::vector<Layer>& model, const std::function<void()>& between) {
    ID3D11DeviceContext* x = v0.ctx();
    paintBalls(v0, cam);
    struct Sheet { float pos[4], before[4], tam[4], color[4], din[4]; };
    struct Mesh {
        float line[3][4], color[4], vel[4];
        int sub[4];
        float blend[4], din[4];
    };
    struct Ribbon { float pos[4], before[4], tam[4], uv[4], color[4], din[4]; };
    struct Batch {
        const Alive* i;
        const FxEmitter* e;
        const Alive1* v;
        UINT from, n;
    };
    std::vector<Batch> batches;
    // models that follow a mirrored owner; the ones that face the camera turn to it by themselves
    const auto inMirror = [](const Alive& i, const FxEmitter& e) { return e.local && e.faces < 0 && isMirrored(i.m); };
    const auto onlyModel = [&] {
        for (const Layer& l : model) l.draw();
    };
    std::vector<char> raw;
    // box around each effect, which says how far it is
    struct Box {
        Vec3 smallest{1e9f, 1e9f, 1e9f}, largest{-1e9f, -1e9f, -1e9f};
        void add(const Vec3& p, const Vec3& half) {
            smallest = {std::min(smallest.x, p.x - half.x), std::min(smallest.y, p.y - half.y), std::min(smallest.z, p.z - half.z)};
            largest = {std::max(largest.x, p.x + half.x), std::max(largest.y, p.y + half.y), std::max(largest.z, p.z + half.z)};
        }
    };
    std::map<const Alive*, Box> boxes;
    // What an equip or reload leaves still until the state ends is a backdrop, and goes under the permanent effects: over them,
    // the energy diamond of the Blackspyre went out for some frames before coming back.
    struct Turned {
        const Alive* i;
        bool backdrop;
    };
    std::vector<Turned> order;
    for (const Alive& i : living_)
        if (!i.hidden) {
            if (i.place->vanishes & 16384) order.push_back({&i, true});
            order.push_back({&i, false});
        }
    std::stable_sort(order.begin(), order.end(), [](const Turned& a, const Turned& b) {
        return a.i->place->order != b.i->place->order ? a.i->place->order < b.i->place->order : a.backdrop && !b.backdrop;
    });
    static_assert(sizeof(Sheet) == 80 && sizeof(Mesh) == 128 && sizeof(Ribbon) == 96);
    // Ribbon: connects the particles in the order they were born and, while still emitting, reaches the origin. Between two
    // particles the path is a smooth curve. The width is size X to each side (assumption).
    auto weave = [](const FxEmitter& e, const Alive1& v, const Alive& i, const Camera& cam, std::vector<Ribbon>& r) {
        const float scale = std::sqrt(i.m[0] * i.m[0] + i.m[1] * i.m[1] + i.m[2] * i.m[2]);
        struct Node {
            Vec3 pos;
            float tam, distant, t;
            const P1* p;
        };
        std::vector<Node> nodes;
        if (e.beam) {
            // a straight strip facing the camera; the texture starts at the back end
            const Alive::Way& w = i.way;
            const float long1 = w.head - w.tail;
            if (long1 <= .01f) return;
            const Vec3 ends[2] = {w.from + w.dir * w.tail, w.from + w.dir * w.head};
            const P1& p = v.ps.front();
            const Vec3 up = unit(cross(w.dir, cam.eye - ends[0]));
            for (int k = 0; k < 2; k++) {
                Ribbon f{};
                const Vec3 behind = ends[k] - w.dir * long1;
                std::memcpy(f.before, &behind, 12);
                f.tam[0] = f.tam[1] = p.tam.x;
                f.tam[2] = p.spin;
                std::memcpy(f.color, p.color, 16);
                std::memcpy(f.din, p.din, 16);
                f.pos[3] = p.t;
                f.uv[0] = f.uv[2] = float(k) * (e.ribbonStep > 0 ? long1 / e.ribbonStep : 1);
                for (int c = 0; c < 2; c++) {
                    const Vec3 q = ends[k] + up * (c ? -p.tam.x : p.tam.x);
                    std::memcpy(f.pos, &q, 12);
                    f.uv[1] = f.uv[3] = float(c);
                    r.push_back(f);
                }
            }
            return;
        }
        for (const P1& p : v.ps)
            nodes.push_back({e.local ? transformPoint(p.pos, i.m) : p.pos, p.tam.x * scale, p.distant, p.t, &p});
        if (!v.end && !i.off) {
            const Vec3 o = transformPoint(e.origin, i.m);
            const Node u = nodes.back();
            // one just born is still at the origin, and what is between them has no direction
            const float before = nodes.size() > 1 ? size(u.pos - nodes[nodes.size() - 2].pos) : 0;
            if (size(o - u.pos) > std::max(.01f, before * .05f)) nodes.push_back({o, u.tam, u.distant + size(o - u.pos), 0, u.p});
        }
        if (nodes.size() < 2) return;
        const size_t n = nodes.size();
        Vec3 side{0, 0, 1};
        // The direction at a node, by unit of length. The last stretch is shorter than the others: with a direction as long as theirs
        // the curve went back on itself and the strip turned over, as a blade across it.
        const auto along = [&](size_t k) {
            const size_t from = k ? k - 1 : 0, to = std::min(k + 1, n - 1);
            float length = 0;
            for (size_t q = from; q < to; q++) length += size(nodes[q + 1].pos - nodes[q].pos);
            return length > 0 ? (nodes[to].pos - nodes[from].pos) * (1 / length) : Vec3{};
        };
        for (size_t k = 0; k + 1 < n; k++) {
            const Node &a = nodes[k], &b = nodes[k + 1];
            const float length = size(b.pos - a.pos);
            const Vec3 ta = along(k) * length, tb = along(k + 1) * length;
            const int parts = std::clamp(int(length), 1, 6);
            for (int j = 0; j < parts + (k + 2 == n ? 1 : 0); j++) {
                const float s = float(j) / float(parts), s2 = s * s, s3 = s2 * s;
                const Vec3 pos = a.pos * (2 * s3 - 3 * s2 + 1) + ta * (s3 - 2 * s2 + s) + b.pos * (3 * s2 - 2 * s3) + tb
                    * (s3 - s2), heading = a.pos * (6 * s2 - 6 * s) + ta * (3 * s2 - 4 * s + 1) + b.pos * (6 * s - 6 * s2) + tb
                    * (3 * s2 - 2 * s);
                Vec3 up = e.ribbonAxis == 1 ? Vec3{i.m[8], i.m[9], i.m[10]} : e.ribbonAxis == 2 ? Vec3{0, 0, 1}
                    : cross(heading, cam.eye - pos);
                if (size(up) > 1e-5f) {
                    up = unit(up);
                    side = up;
                } else up = side;
                auto between = [&](float x, float y) { return x + (y - x) * s; };
                const float tam = between(a.tam, b.tam), u = e.ribbonStep > 0 ? between(a.distant, b.distant) / e.ribbonStep
                    : 1 - (float(k) + s) / float(n - 1);
                Ribbon f{};
                const Vec3 behind = pos - heading;
                f.before[0] = behind.x;
                f.before[1] = behind.y;
                f.before[2] = behind.z;
                f.tam[0] = f.tam[1] = tam;
                f.tam[2] = a.p->spin;
                for (int c = 0; c < 4; c++) {
                    f.color[c] = between(a.p->color[c], b.p->color[c]);
                    f.din[c] = between(a.p->din[c], b.p->din[c]);
                }
                for (int c = 0; c < 2; c++) {
                    const Vec3 q = pos + up * (c ? -tam : tam);
                    f.pos[0] = q.x;
                    f.pos[1] = q.y;
                    f.pos[2] = q.z;
                    f.pos[3] = between(a.t, b.t);
                    // the first coordinate goes once along the whole of it; the second repeats with the distance
                    f.uv[0] = 1 - (float(k) + s) / float(n - 1);
                    f.uv[2] = u;
                    f.uv[1] = f.uv[3] = float(c);
                    r.push_back(f);
                }
            }
        }
    };
    for (const auto& [i, backdrop] : order) {
        const auto& es = i->e->systems[size_t(i->place->system)].emitters;
        for (size_t k = 0; k < es.size(); k++) {
            const FxEmitter& e = es[k];
            const Alive1& v = i->at[k];
            if (v.ps.empty() || e.invisible || e.ballEdge > 0) continue;
            if (study(*i, e, v.ps.size())) continue;
            if ((i->place->vanishes & 16384) && backdrop != (v.ps.front().perLife == 0)) continue;
            if (e.ribbon) {
                std::vector<Ribbon> f;
                weave(e, v, *i, cam, f);
                if (f.size() < 4) continue;
                raw.resize((raw.size() + sizeof(Ribbon) - 1) / sizeof(Ribbon) * sizeof(Ribbon));
                const UINT from = UINT(raw.size() / sizeof(Ribbon));
                raw.resize(raw.size() + f.size() * sizeof(Ribbon));
                std::memcpy(raw.data() + size_t(from) * sizeof(Ribbon), f.data(), f.size() * sizeof(Ribbon));
                batches.push_back({i, &e, &v, from, UINT(f.size())});
                continue;
            }
            const Matrix localReturn = rigidInverse(i->m);
            const size_t tam = e.model < 0 ? sizeof(Sheet) : sizeof(Mesh);
            raw.resize((raw.size() + tam - 1) / tam * tam);
            const UINT from = UINT(raw.size() / tam);
            raw.resize(raw.size() + tam * v.ps.size());
            char* s = raw.data() + size_t(from) * tam;
            const float scale = std::sqrt(i->m[0] * i->m[0] + i->m[1] * i->m[1] + i->m[2] * i->m[2]);
            std::vector<const P1*> queue;
            for (const P1& p : v.ps) queue.push_back(&p);
            if (e.order == 1) std::reverse(queue.begin(), queue.end());
            if (e.order == 2)
                std::stable_sort(queue.begin(), queue.end(), [&](const P1* a, const P1* b) {
                    auto d = [&](const P1* p) { return size((e.local ? transformPoint(p->pos, i->m) : p->pos) - cam.eye); };
                    return d(a) > d(b);
                });
            for (const P1* q : queue) {
                const P1& p = *q;
                Vec3 o = p.orb;
                if (o.x != 0 || o.y != 0 || o.z != 0)
                    o = direction(o, matrix({rotate(p.orbSpin.x * 360, p.orbSpin.y * 360, p.orbSpin.z * 360), {}, {1, 1, 1}}));
                Vec3 pos = p.pos + o, vel = p.vel;
                if (e.local) {
                    pos = transformPoint(pos, i->m);
                    vel = direction(vel, i->m);
                }
                if (p.offset != 0) pos = pos + unit(cam.eye - pos) * p.offset;
                const float sub = e.interpolate == 1 || e.interpolate == 3 ? std::floor(p.sub) : p.sub;
                if (e.model < 0) {
                    const float side = std::max(std::abs(p.tam.x), std::abs(p.tam.y)) * scale;
                    boxes[i].add(pos, {side, side, side});
                    Sheet f;
                    Vec3 a = pos - vel * .008f, sheetPosition = pos;
                    if (e.local) {
                        sheetPosition = transformPoint(sheetPosition, localReturn);
                        a = transformPoint(a, localReturn);
                    }
                    const float ty = e.alignment == 0 || e.alignment == 3 || e.alignment == 4 ? p.tam.x : p.tam.y;
                    f = {{sheetPosition.x, sheetPosition.y, sheetPosition.z, p.t}, {a.x, a.y, a.z, 0}, {p.tam.x * scale * p.turnsX, ty * scale * p.turnsY, p.spin,
                        sub}, {p.color[0], p.color[1], p.color[2], p.color[3]}, {p.din[0], p.din[1], p.din[2], p.din[3]}};
                    std::memcpy(s, &f, sizeof f);
                    s += sizeof f;
                } else {
                    // the model is first turned as its type says and only then stretched: the other way round, the glow of the
                    // Sigil knife went past the tip of the blade
                    Matrix w = matrix({{}, e.modelPivot, {1, 1, 1}})
                        * matrix({rotate(p.rpy.x, p.rpy.y, p.rpy.z), {}, {1, 1, 1}}) * matrix({{}, {}, p.tam})
                        * matrix({rotate(p.spinM.x, p.spinM.y, p.spinM.z), {}, {1, 1, 1}});
                    const Vec3 heading = e.alignment == 4 ? p.pos : p.vel;
                    if ((e.alignment == 2 || e.alignment == 4) && size(heading) > 1e-4f) w = w * layDown(unit(heading));
                    if (e.faces >= 0) {
                        w = w * face(e, cam, pos, vel, e.local ? i->m : matrix({{}, {}, {1, 1, 1}}), p.spin);
                        for (int c = 0; c < 12; c++) w[size_t(c)] *= scale;
                        for (int c = 12; c < 15; c++) w[size_t(c)] *= scale;
                    } else if (e.local) {
                        w = w * i->m;
                        w[12] -= i->m[12];
                        w[13] -= i->m[13];
                        w[14] -= i->m[14];
                    } else w = w * matrix({p.inherited, {}, {scale, scale, scale}});
                    w[12] += pos.x;
                    w[13] += pos.y;
                    w[14] += pos.z;
                    const FxModel& shape = i->e->models[size_t(e.model)];
                    const auto reach = [&](size_t c) {
                        return std::abs(w[c]) * shape.half.x + std::abs(w[c + 4]) * shape.half.y + std::abs(w[c + 8]) * shape.half.z;
                    };
                    boxes[i].add(transformPoint(shape.middle, w), {reach(0), reach(1), reach(2)});
                    Mesh g{};
                    for (int l = 0; l < 3; l++)
                        for (int c = 0; c < 4; c++) g.line[l][c] = w[size_t(c * 4 + l)];
                    std::memcpy(g.color, p.color, 16);
                    const float r = size(vel);
                    const Vec3 u = unit(vel);
                    g.vel[0] = u.x;
                    g.vel[1] = u.y;
                    g.vel[2] = u.z;
                    g.vel[3] = r;
                    const int s0 = std::max(0, int(p.sub));
                    g.sub[0] = s0 % e.columns;
                    g.sub[1] = s0 / e.columns;
                    g.sub[2] = (s0 + 1) % e.columns;
                    g.sub[3] = (s0 + 1) / e.columns;
                    g.blend[0] = p.sub - float(int(p.sub));
                    g.blend[1] = p.t;
                    std::memcpy(g.din, p.din, 16);
                    std::memcpy(s, &g, sizeof g);
                    s += sizeof g;
                }
            }
            batches.push_back({i, &e, &v, from, UINT(v.ps.size())});
        }
    }
    if (batches.empty()) return onlyModel();
    if (raw.size() > fits_) {
        fits_ = UINT(raw.size() * 2);
        Microsoft::WRL::ComPtr<ID3D11Device> d;
        x->GetDevice(&d);
        const CD3D11_BUFFER_DESC b(fits_, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
        data_.Reset();
        if (FAILED(d->CreateBuffer(&b, nullptr, &data_))) {
            fits_ = 0;
            return onlyModel();
        }
    }
    D3D11_MAPPED_SUBRESOURCE mp;
    if (FAILED(x->Map(data_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mp))) return onlyModel();
    std::memcpy(mp.pData, raw.data(), raw.size());
    x->Unmap(data_.Get(), 0);
    pi.released(x);
    // Opaque first; then additive and translucent by priority (the place's plus the material's), in the order the game lists them.
    // As in Unreal, what bends the background comes last, over a copy of the screen that has the others: over an older one, the
    // muzzle flash of the Phaseguard erased half of the reticle.
    Vec3 at{};
    enum Turn { Opaque, Bright, Bends };
    std::set<int> levels;
    for (const Layer& l : model) levels.insert(l.priority);
    for (const Batch& t : batches)
        for (const int k : t.e->parts)
            if (const Paint& p = (*t.i->pin)[size_t(k)]; p.exists && p.blend > 1 && !p.bends())
                levels.insert(t.i->place->order + p.priority);
    std::vector<std::pair<Turn, int>> turns{{Opaque, 0}};
    for (const int level : levels) turns.push_back({Bright, level});
    turns.push_back({Bends, 0});
    const auto distanceOf = [&](const Batch& t) {
        const auto b = boxes.find(t.i);
        return size((b == boxes.end() ? transformPoint({}, t.i->m) : (b->second.smallest + b->second.largest) * .5f) - cam.eye);
    };
    bool drew = false;
    for (const auto& [turn, level] : turns) {
        if (between && &turn == &turns[1].first) {
            between();
            pi.released(x, nullptr, at);
        }
        bool copied = false;
        // Within one priority, each part of the owner comes after the effects farther than it. The effects keep their own order.
        std::vector<std::pair<const Batch*, const Layer*>> line;
        std::vector<const Batch*> rest;
        for (const Batch& t : batches) rest.push_back(&t);
        if (turn == Bright) {
            std::vector<const Layer*> own;
            for (const Layer& l : model)
                if (l.priority == level) own.push_back(&l);
            std::stable_sort(own.begin(), own.end(), [](const Layer* a, const Layer* b) { return a->distance > b->distance; });
            for (const Layer* l : own) {
                std::erase_if(rest, [&](const Batch* t) {
                    if (distanceOf(*t) <= l->distance) return false;
                    line.push_back({t, nullptr});
                    return true;
                });
                line.push_back({nullptr, l});
            }
        }
        for (const Batch* t : rest) line.push_back({t, nullptr});
        for (const auto& [batch, layer] : line) {
            if (layer) {
                if (layer->bends && drew) pi.scene(v0.copyScene());
                pi.released(x, nullptr, at);  // clears the flipbook of the effect drawn before
                layer->draw();
                pi.released(x, nullptr, at);
                continue;
            }
            const Batch& t = *batch;
            const FxEmitter& e = *t.e;
            const Vec3 place = transformPoint({}, t.i->m);
            auto goTo = [&] {
                if (place.x == at.x && place.y == at.y && place.z == at.z) return;
                at = place;
                pi.released(x, nullptr, at);
            };
            auto use = [&](int mat) -> const Paint* {
                const Paint& p = (*t.i->pin)[size_t(mat)];
                if (!p.exists || (p.blend <= 1 ? Opaque : p.bends() ? Bends : Bright) != turn) return nullptr;
                if (turn == Bright && t.i->place->order + p.priority != level) return nullptr;
                if (turn == Bends && !copied) pi.scene(v0.copyScene());
                copied = drew = true;
                return &p;
            };
            if (e.ribbon) {
                const Paint* p = use(e.parts[0]);
                if (!p) continue;
                goTo();
                pi.bind(x, *p, true);
                const UINT st = sizeof(Ribbon), of = 0;
                x->IASetVertexBuffers(0, 1, data_.GetAddressOf(), &st, &of);
                x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
                x->Draw(t.n, t.from);
            } else if (e.model < 0) {
                const Paint* p = use(e.parts[0]);
                if (!p) continue;
                float c[16][4]{};
                auto axis = [&](int k) {
                    Vec3 a{k == 0 ? 1.f : 0.f, k == 1 ? 1.f : 0.f, k == 2 ? 1.f : 0.f};
                    return e.local ? unit(direction(a, t.i->m)) : a;
                };
                // A sheet stretched along its path follows the path even when it is also locked to an axis: with the lock first, the
                // forward streaks of the Popmonz muzzle flash stood upright.
                const int lock = e.alignment == 2 ? 0 : e.axis;
                if (lock >= 7) {
                    const Vec3 a = axis(lock - 7);
                    c[0][0] = a.x;
                    c[0][1] = a.y;
                    c[0][2] = a.z;
                    c[2][2] = 1;
                } else if (lock) {
                    const int k = (lock - 1) % 3;
                    const float s = lock > 3 ? -1.f : 1.f;
                    /* side checked with the Glitchpop signs: the opposite one showed "KILLER KOLA" mirrored and upside down */
                    const Vec3 dir = k == 0 ? axis(1) * s : k == 1 ? axis(0) * -s : axis(1) * -s, upward = k == 2 ? axis(0)
                        : axis(2);
                    c[0][0] = -dir.x;
                    c[0][1] = -dir.y;
                    c[0][2] = -dir.z;
                    c[0][3] = 1;
                    c[1][0] = -upward.x;
                    c[1][1] = -upward.y;
                    c[1][2] = -upward.z;
                    c[1][3] = 1;
                    c[2][0] = 1;
                } else c[2][e.alignment == 2 || e.alignment == 4 ? 1 : e.alignment == 3 ? 3 : 0] = 1;
                c[5][0] = float(e.columns);
                c[5][1] = float(e.lines);
                c[5][2] = 1.f / float(e.columns);
                c[5][3] = 1.f / float(e.lines);
                c[8][0] = 1;
                if (lock >= 8)
                    c[8][1] = 1.5707963f;  /* locked by one axis only: in X the width runs along it; in Y and Z, the height */
                c[8][3] = 60;
                c[10][0] = e.pivot[0] - .5f;
                c[10][1] = e.pivot[1] - .5f;
                c[10][3] = 1;
                pi.sheet(x, c, sizeof c);
                pi.bind(x, *p, true);
                ID3D11Buffer* b[2] = {corner_.Get(), data_.Get()};
                const UINT st[2] = {8, sizeof(Sheet)}, of[2] = {0, 0};
                x->IASetVertexBuffers(0, 2, b, st, of);
                x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
                if (e.local) pi.released(x, &t.i->m, place);
                else goTo();
                x->DrawInstanced(4, t.n, 0, t.from);
                if (e.local) pi.released(x, nullptr, at);
            } else {
                const FxModel& m = t.i->e->models[size_t(e.model)];
                if (!m.vb) continue;
                goTo();
                // the instances already carry the mirror; the materials with letters look for it in the numbers of the piece
                const bool across = inMirror(*t.i, e);
                if (across) pi.released(x, &kAcross, place);
                pi.mesh(x, e.columns, e.lines);
                ID3D11Buffer* b[2] = {m.vb.Get(), data_.Get()};
                const UINT st[2] = {76, sizeof(Mesh)}, of[2] = {0, 0};
                x->IASetVertexBuffers(0, 2, b, st, of);
                x->IASetIndexBuffer(m.ib.Get(), DXGI_FORMAT_R32_UINT, 0);
                x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                for (size_t k = 0; k < m.parts.size(); k++)
                    if (const Paint* p = use(e.parts[k])) {
                        pi.bind(x, *p);
                        x->DrawIndexedInstanced(UINT(m.parts[k].total), t.n, UINT(m.parts[k].start), 0, t.from);
                    }
                if (across) pi.released(x, nullptr, at);
            }
        }
    }
    x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    x->OMSetBlendState(nullptr, nullptr, ~0u);
    x->RSSetState(nullptr);
}
