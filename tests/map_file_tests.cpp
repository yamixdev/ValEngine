// Exercise the real map reader without a game installation or graphics device.
#include "engine/assets/map_file.h"
#include <cstdio>
#include <filesystem>
#include <fstream>

static bool readTriangle(uint32_t last, std::string& error) {
    const std::filesystem::path file = "map_file_tests.bin";
    {
        std::ofstream out(file, std::ios::binary);
        const auto write = [&](const auto& value) {
            out.write(reinterpret_cast<const char*>(&value), sizeof value);
        };
        out.write(kMapVersions[7], 4); // legacy TRMa fixture
        write(Vec3{}); write(Vec3{}); write(Vec3{});
        const float fog[12]{};
        write(fog);
        for (int i = 0; i < 4; ++i) write(0); // reflection, spawns, textures, materials
        write(1); // meshes
        write(0); write(3); write(3); write(1); // name length, vertices, indices, sections
        const Vertex vertices[3]{{{0, 0, 0}}, {{0, 1, 0}}, {{0, 0, 1}}};
        write(vertices);
        write(0u); write(1u); write(last);
        write(SectionCpu{0, 0, 3});
        for (int i = 0; i < 8; ++i) write(0); // colors, pieces, collision x3, falls, parts, sounds
    }
    MapCpu map;
    const bool loaded = loadMap(file.wstring(), map, error);
    std::filesystem::remove(file);
    return loaded;
}

static bool readEmptyProgram(int lives, std::string& error) {
    const std::filesystem::path file = "map_file_empty_program.bin";
    {
        std::ofstream out(file, std::ios::binary);
        const auto write = [&](const auto& value) {
            out.write(reinterpret_cast<const char*>(&value), sizeof value);
        };
        out.write(kMapVersions[0], 4);
        write(Vec3{}); write(Vec3{}); write(Vec3{});
        const float fog[12]{};
        write(fog);
        for (int i = 0; i < 3; ++i) write(0); // reflection, spawns, textures
        write(1); // material
        write(0); write(1); write(-1); write(-1); write(-1); // name, mode, textures
        write(Vec3{});
        write(-1); write(-1); write(-1);
        const int remaining[9]{};
        write(remaining);
        const float parameters[20]{};
        write(parameters);
        write(1); write(0); write(0); // program count, empty shader text, layers flag
        write(0); write(0); write(0); write(0); write(-1); write(lives); // program, constants, textures, samplers, since, lives
        write(0); write(-1); // meshes, end of extra layers
        for (int i = 0; i < 14; ++i) write(0); // colors, pieces, collisions, falls, parts, sounds, ropes/winds/rope sounds/portals/sounds
    }
    MapCpu map;
    const bool loaded = loadMap(file.wstring(), map, error);
    std::filesystem::remove(file);
    return loaded;
}

int main() {
    std::string error;
    if (!readTriangle(2, error)) return std::fprintf(stderr, "valid map failed: %s\n", error.c_str()), 1;
    error.clear();
    if (!readEmptyProgram(0, error)) return std::fprintf(stderr, "empty constants map failed: %s\n", error.c_str()), 1;
    error.clear();
    if (readEmptyProgram(1, error) || error != "bad program of a material")
        return std::fprintf(stderr, "zero-sized life records were not rejected\n"), 1;
    for (uint32_t index : {3u, ~0u}) {
        error.clear();
        if (readTriangle(index, error) || error != "bad mesh vertex index")
            return std::fprintf(stderr, "invalid index %u was not rejected by mesh validation\n", index), 1;
    }
}
