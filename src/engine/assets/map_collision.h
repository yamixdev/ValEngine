// Map collision groups are stored as all triangle corners followed by one surface byte per triangle.
#pragma once
#include "engine/core/file_reader.h"

inline void readCollisionGroup(FileReader& l, World& world, int who) {
    static_assert(sizeof(Vec3) == 12);
    const size_t n = l.count(37);
    const auto corners = l.take(n * 36), surfaces = l.take(n);
    world.expect(n);
    for (size_t i = 0; i < n; i++) {
        // The on-disk buffer can be unaligned: copy only one triangle into an aligned object.
        // No temporary vectors duplicating the file's corners and surface bytes.
        Vec3 triangle[3];
        std::memcpy(triangle, corners.data() + i * 36, sizeof triangle);
        world.add(triangle[0], triangle[1], triangle[2], who, static_cast<unsigned char>(surfaces[i]));
    }
}
