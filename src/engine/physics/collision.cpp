#include "engine/physics/collision.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <numeric>
#include <utility>

void World::add(const Vec3& a, const Vec3& b, const Vec3& c, int who, int surface, int part) {
    const Vec3 n = cross(b - a, c - a);
    if (!(dot(n, n) > 1e-4f))
        return;  // discards triangles with no area or invalid
    tri_.push_back({a, b, c, std::min({a.z, b.z, c.z}), std::max({a.z, b.z, c.z}), std::min({a.x, b.x, c.x}),
        std::max({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y}), static_cast<unsigned char>(who),
        static_cast<unsigned char>(surface), static_cast<unsigned char>(part + 1)});
    if (size_t(part + 1) >= parts_.size()) parts_.resize(size_t(part + 2));
}

void World::movePart(int part, float up, bool gone) {
    if (size_t(part + 1) < parts_.size()) parts_[size_t(part + 1)] = {up, gone};
}

void World::add(const Box& c, int who, int surface) {
    auto v = [&](int i) { return Vec3{i & 1 ? c.max.x : c.min.x, i & 2 ? c.max.y : c.min.y, i & 4 ? c.max.z : c.min.z}; };
    static const int q[] = {0,3,1,0,2,3, 4,5,7,4,7,6, 0,1,5,0,5,4, 2,7,3,2,6,7, 0,6,2,0,4,6, 1,3,7,1,7,5};
    for (int i = 0; i < 36; i += 3) add(v(q[i]), v(q[i + 2]), v(q[i + 1]), who, surface);
}

int World::cell(float v, float base, int n) const { return std::clamp(int(std::floor((v - base) / kCell)), 0, n - 1); }

// Triangles with a corner in the same place belong together.
void World::joinBodies() {
    std::vector<uint32_t> parent(tri_.size());
    std::iota(parent.begin(), parent.end(), 0u);
    const auto root = [&](uint32_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    // a table of the corners seen so far, each with one of its triangles
    struct Corner {
        Vec3 p;
        uint32_t tri = ~0u;
    };
    std::vector<Corner> seen(std::bit_ceil(tri_.size() * 2 + 16));
    const auto bucket = [&](const Vec3& p, uint32_t i) {
        uint64_t h = tri_[i].part;
        for (const float f : {p.x, p.y, p.z}) h = (h ^ std::bit_cast<uint32_t>(f)) * 0x9E3779B97F4A7C15ull, h ^= h >> 32;
        return size_t(h) & (seen.size() - 1);
    };
    size_t used = 0;
    for (uint32_t i = 0; i < tri_.size(); i++)
        for (const Vec3& v : {tri_[i].a, tri_[i].b, tri_[i].c}) {
            const Vec3 p{v.x + 0.f, v.y + 0.f, v.z + 0.f};  // -0 is 0
            size_t k = bucket(p, i);
            while (seen[k].tri != ~0u && !(seen[k].p.x == p.x && seen[k].p.y == p.y && seen[k].p.z == p.z && tri_[seen[k].tri].part == tri_[i].part))
                k = (k + 1) & (seen.size() - 1);
            if (seen[k].tri != ~0u) {
                parent[root(i)] = root(seen[k].tri);
                continue;
            }
            seen[k] = {p, i};
            // Disconnected triangles can contribute three distinct corners each. Keep free
            // slots for probing without enlarging the common shared-vertex case.
            if (++used == seen.size() * 3 / 4 && used < tri_.size() * 3) {
                std::vector<Corner> old(seen.size() * 2);
                seen.swap(old);
                for (const Corner& c : old) if (c.tri != ~0u) {
                    size_t slot = bucket(c.p, c.tri);
                    while (seen[slot].tri != ~0u) slot = (slot + 1) & (seen.size() - 1);
                    seen[slot] = c;
                }
            }
        }
    for (uint32_t i = 0; i < tri_.size(); i++) tri_[i].body = root(i);
}

void World::prepare() {
    if (tri_.empty()) return;
    const auto bodies = std::async(std::launch::async, [this] { joinBodies(); });  // it only writes what nothing here reads
    float x1 = -1e30f, y1 = -1e30f;
    x0_ = y0_ = 1e30f;
    for (const Tri& t : tri_)
        for (const Vec3* p : {&t.a, &t.b, &t.c}) {
            x0_ = std::min(x0_, p->x);
            y0_ = std::min(y0_, p->y);
            x1 = std::max(x1, p->x);
            y1 = std::max(y1, p->y);
        }
    nx_ = std::clamp(int((x1 - x0_) / kCell) + 1, 1, 2000);
    ny_ = std::clamp(int((y1 - y0_) / kCell) + 1, 1, 2000);
    auto each = [&](auto f) {
        for (uint32_t i = 0; i < tri_.size(); i++) {
            const Tri& t = tri_[i];
            const int ax = cell(std::min({t.a.x, t.b.x, t.c.x}), x0_, nx_), bx = cell(std::max({t.a.x, t.b.x, t.c.x}), x0_, nx_);
            const int ay = cell(std::min({t.a.y, t.b.y, t.c.y}), y0_, ny_), by = cell(std::max({t.a.y, t.b.y, t.c.y}), y0_, ny_);
            for (int y = ay; y <= by; y++)
                for (int x = ax; x <= bx; x++) f(size_t(y) * nx_ + x, i);
        }
    };
    start_.assign(size_t(nx_) * ny_ + 1, 0);
    each([&](size_t c, uint32_t) { start_[c + 1]++; });
    for (size_t i = 1; i < start_.size(); i++) start_[i] += start_[i - 1];
    items_.resize(start_.back());
    auto pos = start_;
    each([&](size_t c, uint32_t i) { items_[pos[c]++] = i; });
}

static Vec3 nearTri(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const float d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Vec3 bp = p - b;
    const float d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
    const Vec3 cp = p - c;
    const float d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const float k = 1 / (va + vb + vc);
    return a + ab * (vb * k) + ac * (vc * k);
}

// Point of the vertical segment closest to the triangle: alternates projections, which converge because both are convex.
static void nearSegTri(Vec3 pe, float z0, float z1, Vec3 a, Vec3 b, Vec3 c, Vec3& s, Vec3& t) {
    // The crossing of the segment with the plane, when it exists, is the best starting point.
    const Vec3 n = cross(b - a, c - a);
    float z = z0;
    if (std::fabs(n.z) > 1e-6f) z = std::clamp(a.z - (n.x * (pe.x - a.x) + n.y * (pe.y - a.y)) / n.z, z0, z1);
    s = {pe.x, pe.y, z};
    for (int i = 0; i < 6; i++) {
        t = nearTri(s, a, b, c);
        const float nz = std::clamp(t.z, z0, z1);
        if (std::fabs(nz - s.z) < 1e-3f) break;
        s.z = nz;
    }
}

GroundContact World::deeper(Vec3 pes, float radius, float height) const {
    GroundContact r;
    constexpr float kTie = .01f;
    if (start_.empty()) return r;
    const int ax = cell(pes.x - radius, x0_, nx_), bx = cell(pes.x + radius, x0_, nx_), ay = cell(pes.y - radius, y0_, ny_),
        by = cell(pes.y + radius, y0_, ny_);
    for (int y = ay; y <= by; y++)
        for (int x = ax; x <= bx; x++) {
            const size_t c = size_t(y) * nx_ + x;
            for (uint32_t i = start_[c]; i < start_[c + 1]; i++) {
                const Tri& t = tri_[items_[i]];
                const Part& part = parts_[t.part];
                if (part.gone) continue;
                const Vec3 p{pes.x, pes.y, pes.z - part.up};  // the capsule moves instead of the part
                if (t.who == 2 || t.zmin > p.z + height || t.zmax < p.z || t.xmin > p.x + radius || t.xmax < p.x - radius
                    || t.ymin > p.y + radius || t.ymax < p.y - radius)
                    continue;
                const float z0 = p.z + radius, z1 = std::max(z0, p.z + height - radius);
                Vec3 s, q;
                nearSegTri(p, z0, z1, t.a, t.b, t.c, s, q);
                Vec3 d = s - q;
                const float d2 = dot(d, d);
                if (d2 >= radius * radius) continue;
                const float dist = std::sqrt(d2), background = radius - dist;
                if (background < r.background - kTie) continue;
                Vec3 f = cross(t.b - t.a, t.c - t.a);
                f = f * (1 / std::sqrt(dot(f, f)));
                // the edge of a floor also belongs to its side: the flattest of the two says what is touched
                const Vec3 touched = q + Vec3{0, 0, part.up}, apart = touched - r.point;
                if (r.found && dot(apart, apart) < kTie) {
                    r.faceZ = std::max(r.faceZ, std::fabs(f.z));
                    continue;
                }
                if (background <= r.background) continue;
                if (dist < 1e-3f) {
                    d = {p.x - q.x, p.y - q.y, p.z + height / 2 - q.z};
                    f = dot(f, d) < 0 ? f * -1 : f;
                    d = f;
                } else d = d * (1 / dist);
                r = {background, d, q + Vec3{0, 0, part.up}, std::fabs(f.z), true};
            }
        }
    return r;
}

// Calls visit(triangle, t, normal) for each triangle the ray crosses before until, which visit can shorten. The same triangle may
// come more than once.
template <class Visit> void World::along(const Vec3& from, const Vec3& d, bool withInvisible, float& until, Visit visit) const {
    if (start_.empty()) return;
    // column by column of the axis it moves most along, and in each only the cells it crosses, with some room for the rounding
    const bool byX = std::fabs(d.x) >= std::fabs(d.y);
    const float a0 = byX ? from.x : from.y, da = byX ? d.x : d.y, b0 = byX ? from.y : from.x, db = byX ? d.y : d.x;
    const float baseA = byX ? x0_ : y0_, baseB = byX ? y0_ : x0_;
    const int na = byX ? nx_ : ny_, nb = byX ? ny_ : nx_, first = cell(a0, baseA, na), last = cell(a0 + da, baseA, na), way = da < 0 ? -1 : 1;
    constexpr float kRoom = 1;
    for (int k = first;; k += way) {
        float s0 = 0, s1 = 1;
        if (std::fabs(da) > 1e-3f) {
            const float lo = baseA + float(k) * kCell - kRoom, hi = lo + kCell + 2 * kRoom, p = (lo - a0) / da, q = (hi - a0) / da;
            // the cells at the edges also hold what is out of the grid
            if (k != first) s0 = std::clamp(std::min(p, q), 0.f, 1.f);
            if (k != last) s1 = std::clamp(std::max(p, q), 0.f, 1.f);
        }
        if (s0 > until) break;
        const float m0 = b0 + db * s0, m1 = b0 + db * s1;
        // what is all above or all below this stretch of the ray is most of the map
        const float z0 = from.z + d.z * s0, z1 = from.z + d.z * s1, low = std::min(z0, z1) - kRoom, high = std::max(z0, z1) + kRoom;
        const int lowest = cell(std::min(m0, m1) - kRoom, baseB, nb), highest = cell(std::max(m0, m1) + kRoom, baseB, nb);
        for (int j = lowest; j <= highest; j++) {
            const size_t c = byX ? size_t(j) * nx_ + k : size_t(k) * nx_ + j;
            for (uint32_t i = start_[c]; i < start_[c + 1]; i++) {
                const Tri& t = tri_[items_[i]];
                const Part& part = parts_[t.part];
                if (t.zmax + part.up < low || t.zmin + part.up > high || t.who == (withInvisible ? 2 : 1) || part.gone) continue;
                const Vec3 e1 = t.b - t.a, e2 = t.c - t.a, p = cross(d, e2);
                const float det = dot(e1, p);
                if (std::fabs(det) < 1e-6f) continue;
                const Vec3 v = from - t.a - Vec3{0, 0, part.up};
                const float a = dot(v, p) / det;
                if (a < 0 || a > 1) continue;
                const Vec3 q = cross(v, e1);
                const float b = dot(d, q) / det;
                if (b < 0 || a + b > 1) continue;
                const float h = dot(e2, q) / det;
                if (h < 0 || h >= until) continue;
                const Vec3 n = cross(e1, e2);
                visit(t, h, n * (1 / std::sqrt(dot(n, n))));
            }
        }
        if (k == last) break;
    }
}

RayHit World::raycast(Vec3 from, Vec3 until, bool withInvisible) const {
    RayHit r;
    const Vec3 d = until - from;
    float nearest = 1;
    along(from, d, withInvisible, nearest, [&](const Tri& t, float h, const Vec3& n) {
        nearest = h;
        r = {h, dot(n, d) > 0 ? n * -1 : n, true, t.surface, int(t.part) - 1};
    });
    return r;
}

std::vector<Stretch> World::through(Vec3 from, Vec3 until) const {
    struct Side {
        const Tri* tri;
        float t;
        Vec3 n;
        bool enters;
    };
    std::vector<Side> sides;
    const Vec3 d = until - from;
    float all = 1;
    along(from, d, false, all, [&](const Tri& t, float h, const Vec3& n) {
        sides.push_back({&t, h, n * -1, dot(n, d) > 0});
    });
    std::sort(sides.begin(), sides.end(), [](const Side& a, const Side& b) {
        return a.tri->body != b.tri->body ? a.tri->body < b.tri->body : a.t != b.t ? a.t < b.t : a.enters > b.enters;
    });
    // two triangles that share an edge, and a model placed twice, count once
    const float same = .02f / std::max(1.f, std::sqrt(dot(d, d)));
    std::vector<Stretch> r;
    std::vector<const Side*> open;
    const auto sheet = [&](const Side& q) { r.push_back({q.t, q.t, q.n, q.n * -1, q.tri->surface, true, int(q.tri->part) - 1}); };
    for (size_t i = 0; i < sides.size(); i++) {
        const Side& s = sides[i];
        if (!i || sides[i - 1].tri->body != s.tri->body) {
            for (const Side* o : open) sheet(*o);
            open.clear();
        }
        bool repeated = false;
        for (size_t k = i; k-- > 0 && sides[k].tri->body == s.tri->body && s.t - sides[k].t <= same;) repeated |= sides[k].enters == s.enters;
        if (repeated) continue;
        if (s.enters) open.push_back(&s);
        else if (open.empty()) sheet(s);
        else {
            r.push_back({open.back()->t, s.t, open.back()->n, s.n, open.back()->tri->surface, false, int(s.tri->part) - 1});
            open.pop_back();
        }
    }
    for (const Side* o : open) sheet(*o);
    const auto byStart = [](const Stretch& a, const Stretch& b) { return a.in < b.in; };
    std::sort(r.begin(), r.end(), byStart);
    // one side of the solid can be a model and the other side another one: the start without an end goes until the next lone end
    std::vector<size_t> starts;
    std::vector<bool> used(r.size());
    for (size_t i = 0; i < r.size(); i++) {
        if (!r[i].sheet) continue;
        if (dot(r[i].nIn, d) < 0) starts.push_back(i);
        else if (!starts.empty()) {
            Stretch& s = r[starts.back()];
            s.out = r[i].in;
            s.nOut = r[i].nIn;
            s.sheet = false;
            used[i] = true;
            starts.pop_back();
        }
    }
    size_t kept = 0;
    for (size_t i = 0; i < r.size(); i++)
        if (!used[i]) r[kept++] = r[i];
    r.resize(kept);
    return r;
}

bool World::sees(Vec3 from, Vec3 until) const {
    constexpr float kInside = 300;  // the fog of FXC_Global_Nearsight goes from 250 to 350
    const Vec3 d = until - from;
    const float away = std::sqrt(dot(d, d));
    for (const Veil& v : veils) {
        const Vec3 o = from - v.center;
        const float r2 = v.radius * v.radius, c = dot(o, o) - r2;
        if (c <= 0) {
            if (away > kInside) return false;
            continue;
        }
        if (away < 1e-3f) continue;
        const float b = dot(o, d) / away, h = b * b - c;
        if (h > 0 && b < 0 && -b - std::sqrt(h) < away) return false;
    }
    return !raycast(from, until).found;
}
