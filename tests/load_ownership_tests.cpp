// No imported data or graphics device required: synthetic map ownership and navigation handoff.
#include <cstddef>
#include <utility>
#include "engine/assets/map_collision.h"
#include "game/maps/map_parts.h"
#include "game/maps/ways.h"
#include <cstdio>
#include <future>

namespace {
    int failures = 0;
    void check(const char* name, bool pass) {
        std::printf("%s %s\n", pass ? "ok  " : "FAIL", name);
        failures += !pass;
    }

    bool acceptsTexture(int format, int w, int h, std::initializer_list<int> sizes) {
        FileReader l;
        const auto integer = [&](int n) {
            const char* data = reinterpret_cast<const char*>(&n);
            l.b.insert(l.b.end(), data, data + sizeof n);
        };
        integer(int(sizes.size()));
        for (int n : sizes) {
            integer(n);
            l.b.insert(l.b.end(), size_t(n), char(1));
        }
        TextureCpu t{format, 0, w, h, {}};
        try { readTextureMips(l, t); }
        catch (const std::runtime_error&) { return false; }
        return t.mips.size() == sizes.size() && l.p == l.b.size();
    }
}

int main() {
    check("R8 gradient requires a base level", !acceptsTexture(61, 2, 1, {}));
    check("mip count bounded by dimensions", acceptsTexture(61, 2, 1, {2, 1}) && !acceptsTexture(61, 2, 1, {2, 1, 1}));
    check("R16 input cannot use the smaller BC5 block size",
        acceptsTexture(56, 4, 4, {32}) && !acceptsTexture(56, 4, 4, {16}));
    check("RGBA16F requires eight bytes per pixel", !acceptsTexture(10, 4, 4, {16}) && acceptsTexture(10, 4, 4, {128}));
    check("cube mips contain six square faces", acceptsTexture(110, 2, 2, {192, 48})
        && !acceptsTexture(110, 2, 2, {192, 47}) && !acceptsTexture(110, 2, 1, {96}));
    check("BC1 lower mips retain a full block", acceptsTexture(1, 4, 4, {8, 8, 8}) && !acceptsTexture(1, 4, 4, {8, 4}));

    // 22 isolated triangles need 66 slots. A fixed bit_ceil(2 * 22 + 16)
    // table has only 64, so probing for the 65th corner used to hang.
    World isolated;
    for (int i = 0; i < 22; ++i) {
        const float x = float(i * 10);
        isolated.add({x, 0, 0}, {x, 6, 0}, {x, 0, 6}, 0, i);
    }
    isolated.prepare();
    check("isolated collision triangles finish preparing and remain distinct",
        isolated.through({-1, 1, 1}, {211, 1, 1}).size() == 22);

    // Two unaligned triangles followed by two distinct surface bytes, as stored in each group.
    FileReader reader;
    reader.b.resize(1);
    reader.p = 1;
    const auto append = [&](const void* input, size_t count) {
        const auto* data = static_cast<const char*>(input);
        reader.b.insert(reader.b.end(), data, data + count);
    };
    const int two = 2, zero = 0;
    const Vec3 triangles[6]{{0, -100, 0}, {0, 100, 0}, {0, 0, 200},
        {200, -100, 0}, {200, 100, 0}, {200, 0, 200}};
    const unsigned char surfaces[]{5, 200};
    append(&zero, sizeof zero);
    append(&two, sizeof two);
    append(triangles, sizeof triangles);
    append(surfaces, sizeof surfaces);
    append(&two, sizeof two);  // truncated next group
    World read;
    readCollisionGroup(reader, read, 0);
    check("empty collision group consumes only the count", reader.p == 5 && read.triangles() == 0);
    readCollisionGroup(reader, read, 1);
    check("collision reader preserves stream position and group count", reader.p == reader.b.size() - 4 && read.triangles() == 2);
    read.prepare();
    check("collision reader preserves surface bytes and collision filters",
        !read.raycast({-100, 0, 70}, {100, 0, 70}).found
        && read.raycast({-100, 0, 70}, {100, 0, 70}, true).surface == 5
        && read.raycast({100, 0, 70}, {300, 0, 70}, true).surface == 200);
    bool threw = false;
    try { readCollisionGroup(reader, read, 0); } catch (const std::runtime_error&) { threw = true; }
    check("truncated collision group is rejected before changing the world", threw && read.triangles() == 2);

    MapCpu map;
    const auto emptyColors = map.drawColors();
    check("empty map supplies one opaque-white color", emptyColors.size() == 1 && emptyColors[0] == ~0u);
    map.colors = {0x12345678, 0xabcdef01};
    const auto colors = map.drawColors();
    check("non-empty upload borrows original color storage, with unchanged values",
        colors.data() == map.colors.data() && colors.size() == 2 && colors[0] == 0x12345678 && colors[1] == 0xabcdef01);

    map.textures.resize(2);
    map.materials.resize(4);
    map.meshes.resize(3);
    map.pieces.resize(5);
    map.reflection.resize(8);
    map.sun = {0, 0, 1};
    map.spawnPoints.push_back({{-225, 0, 1}, 0});
    map.fallZones.push_back(FallZone::fromBox({{-400, -400, -500}, {400, 400, -10}}));
    map.partSounds.resize(1);
    map.partSounds.front().event.name = "synthetic door";
    map.parts.resize(1);
    map.parts.front().opens = {0, 0, 500};
    map.parts.front().life = 1;
    map.parts.front().switches.push_back({.lamp = 0});
    map.collision.add({{-300, -300, -50}, {300, 300, 0}});
    // Closed full-width door at x=0. CCW winding is immaterial for raycast.
    map.collision.add({0, -300, 0}, {0, 300, 0}, {0, 300, 180}, 0, 5, 0);
    map.collision.add({0, -300, 0}, {0, 300, 180}, {0, -300, 180}, 0, 5, 0);
    map.collision.veils.push_back({{15, 20, 25}, 35});
    map.collision.partReaches(0, map.parts.front().opens);
    map.collision.prepare();

    // Same order as App::loadLevel: snapshot the closed map first, then initialize the live parts.
    // The draw buffers are released first; delay the async reader until live map parts change.
    const Vec3 from{-225, 0, 100}, until{225, 0, 100};
    const auto blocks = [&](const World& world) { return world.raycast(from, until).found; };
    check("initial collision is closed", blocks(map.collision));
    map.dropDrawData();  // draw data released before navigation snapshot to avoid overlapping peaks
    std::promise<void> start;
    auto ready = start.get_future();
    auto future = std::async(std::launch::async,
        [world = map.collision, signal = std::move(ready), from, until, spawn = map.spawnPoints.front().pos]() mutable {
            World snapshot = std::move(world);
            signal.wait();
            Ways ways;
            ways.find(snapshot, {spawn});
            return snapshot.raycast(from, until).found && !ways.empty() && ways.nearest(spawn) >= 0;
        }).share();
    MapParts parts;
    parts.init(map);
    check("live collision opens while navigation snapshot is waiting", parts.moved(0).z == 500 && !blocks(map.collision));
    check("draw-only vectors release storage", map.textures.capacity() == 0 && map.materials.capacity() == 0
        && map.meshes.capacity() == 0 && map.pieces.capacity() == 0 && map.colors.capacity() == 0 && map.reflection.capacity() == 0);
    check("draw release preserves gameplay data", map.collision.triangles() == 14 && map.collision.veils.size() == 1
        && map.spawnPoints.size() == 1 && map.fallZones.size() == 1 && map.parts.size() == 1
        && map.partSounds.front().event.name == "synthetic door" && map.sun.z == 1);
    check("map part remains usable after draw release", parts.moved(0).z == 500 && parts.lamp(0).y == 10 && !parts.broken(0));
    parts.damage(0, 1);
    check("part break and reset still work after draw release", parts.broken(0));
    parts.reset();
    check("part reset restores open state", !parts.broken(0) && parts.moved(0).z == 500 && !blocks(map.collision));
    start.set_value();
    check("async navigation retains closed-world snapshot despite live reset", future.get());
    map.dropDrawData();
    check("draw release is idempotent and restores fallback color", map.drawColors()[0] == ~0u && map.parts.size() == 1);
    return failures != 0;
}
