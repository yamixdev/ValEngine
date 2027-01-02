#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "engine/core/chunks.h"
#include <windows.h>
#include <compressapi.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

void joinChunks(Bytes& b, const std::wstring& file) {
    if (b.size() < 20 || std::memcmp(b.data() + 4, "JUNT", 4)) return;
    int n;
    long long total;
    std::memcpy(&n, b.data() + 8, 4);
    std::memcpy(&total, b.data() + 12, 8);
    if (n < 0 || size_t(n) != (b.size() - 20) / 20 || total < 4 || total > (1ll << 31))
        throw std::runtime_error("bad chunk list");
    struct Part {
        std::string name;
        size_t from, tam;
    };
    std::vector<Part> ps;
    size_t p = 4;
    for (int i = 0; i < n; i++) {
        const unsigned char* q = reinterpret_cast<const unsigned char*>(b.data()) + 20 + size_t(i) * 20;
        std::string s;
        for (int k = 0; k < 16; k++) {
            s += "0123456789abcdef"[q[k] >> 4];
            s += "0123456789abcdef"[q[k] & 15];
        }
        int t;
        std::memcpy(&t, q + 16, 4);
        if (t <= 0 || size_t(t) > size_t(total) - p) throw std::runtime_error("bad chunk list");
        ps.push_back({s, p, size_t(t)});
        p += size_t(t);
    }
    if (p != size_t(total)) throw std::runtime_error("bad chunk list");
    Bytes outside(p);
    std::memcpy(outside.data(), b.data(), 4);
    const auto folder = std::filesystem::path(file).parent_path().parent_path() / "chunks";
    std::atomic<size_t> turn = 0;
    std::atomic<int> bad = -1;
    auto work = [&] {
        DECOMPRESSOR_HANDLE h = nullptr;
        if (!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &h)) {
            bad = 0;
            return;
        }
        for (size_t i; bad < 0 && (i = turn++) < ps.size();) {
            const Part& q = ps[i];
            std::ifstream f(folder / q.name.substr(0, 2) / q.name, std::ios::binary | std::ios::ate);
            std::vector<char> c;
            if (f) {
                c.resize(size_t(f.tellg()));
                f.seekg(0);
                f.read(c.data(), std::streamsize(c.size()));
            }
            SIZE_T gave = 0;
            bool ok = bool(f) && !c.empty();
            if (ok && c.size() == q.tam) std::memcpy(outside.data() + q.from, c.data(), q.tam);
            else if (ok)
                ok = Decompress(h, c.data(), c.size(), outside.data() + q.from, q.tam, &gave) && gave == q.tam;
            if (!ok) bad = int(i);
        }
        CloseDecompressor(h);
    };
    std::vector<std::thread> ts;
    for (unsigned k = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); k > 0; k--) ts.emplace_back(work);
    for (auto& t : ts) t.join();
    if (bad >= 0) {
        // missing or damaged chunk: deletes both from the data folder, and the next time the skin is chosen it is read from the
        // game again
        std::error_code e;
        if (size_t(bad) < ps.size())
            std::filesystem::remove(folder / ps[size_t(bad)].name.substr(0, 2) / ps[size_t(bad)].name, e);
        std::filesystem::remove(file, e);
        throw std::runtime_error("incomplete skin in the data folder: choose it again to read it from the game");
    }
    b = std::move(outside);
}
