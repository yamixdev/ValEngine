#include "engine/assets/panes.h"
#include <algorithm>
#include <cmath>

namespace {
    // EAresSurfaceType: the materials of glass have one of these two, and bullets cross the first one more easily
    bool isGlass(int surface) { return surface == 8 || surface == 31; }

    // Nobody is seen behind the dark, the frosted and the dirty glass: they leave a seventh of the light or less.
    bool isDark(const MapCpu& map, const MaterialCpu& m) {
        constexpr int kPowerOfAlpha = 1 << 21, kOfVertices = 4, kWithAlpha = 3;  // options and format of tools/extractor, Materials
        constexpr float kMost = .85f;
        if (!(m.options & kPowerOfAlpha)) return false;
        if (m.options & kOfVertices) return true;  // the dirt on it
        float alpha = m.x[0];
        // the smallest image of the texture has its mean, and begins with the alpha
        if (m.color >= 0)
            if (const TextureCpu& t = map.textures[size_t(m.color)]; t.format == kWithAlpha && !t.mips.empty() && !t.mips.back().empty())
                alpha *= float(t.mips.back()[0]) / 255;
        return std::pow(alpha, m.power) > kMost;
    }
}

std::vector<Pane> findPanes(const MapCpu& map) {
    std::vector<Pane> r;
    for (const PieceCpu& p : map.pieces) {
        const MeshCpu& mesh = map.meshes[size_t(p.mesh)];
        const auto placed = [&](const Vec3& a) {
            return Vec3{a.x * p.m[0] + a.y * p.m[4] + a.z * p.m[8] + p.m[12], a.x * p.m[1] + a.y * p.m[5] + a.z * p.m[9] + p.m[13],
                a.x * p.m[2] + a.y * p.m[6] + a.z * p.m[10] + p.m[14]};
        };
        for (const SectionCpu& s : mesh.s) {
            if (s.material < 0 || size_t(s.material) >= std::min(p.materials.size(), p.surfaces.size())) continue;
            const int surface = p.surfaces[size_t(s.material)];
            const MaterialCpu& material = map.materials[size_t(p.materials[size_t(s.material)])];
            if (!isGlass(surface) || material.mode != 3 || isDark(map, material)) continue;
            for (size_t k = size_t(s.start); k + 2 < size_t(s.start + s.total); k += 3)
                r.push_back({placed(mesh.v[mesh.i[k]].p), placed(mesh.v[mesh.i[k + 1]].p), placed(mesh.v[mesh.i[k + 2]].p), surface});
        }
    }
    return r;
}
