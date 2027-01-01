#include <windows.h>
#include "engine/core/checked_mutex.h"
#include "engine/render/shader.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>

namespace {
    using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;
    CheckedMutex door;
    std::filesystem::path home VAL_GUARDED_BY(door);
    std::map<std::string, Blob> known VAL_GUARDED_BY(door);

    std::string nameOf(const std::string& all) {
        std::string r;
        for (uint64_t h : {14695981039346656037ull, 1099511628211ull}) {
            for (const char c : all) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
            char b[20];
            std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(h));
            r += b;
        }
        return r;
    }

    // Only a whole one: its size is written in it.
    Blob read(const std::filesystem::path& file) {
        std::ifstream f(file, std::ios::binary | std::ios::ate);
        const std::streamoff size = f ? std::streamoff(f.tellg()) : 0;
        Blob b;
        if (size < 32 || size > (1 << 24) || FAILED(D3DCreateBlob(size_t(size), &b))) return nullptr;
        f.seekg(0);
        f.read(static_cast<char*>(b->GetBufferPointer()), size);
        uint32_t whole = 0;
        std::memcpy(&whole, static_cast<const char*>(b->GetBufferPointer()) + 24, 4);
        return f && !std::memcmp(b->GetBufferPointer(), "DXBC", 4) && whole == uint32_t(size) ? b : nullptr;
    }
}

void keepShaders(const std::filesystem::path& folder) {
    std::error_code e;
    std::filesystem::create_directories(folder, e);
    const CheckedLock lock(door);
    home = folder;
}

HRESULT compileShader(const char* source, size_t size, const char* entry, const char* target, UINT flags, ID3DBlob** code, ID3DBlob** why) {
    const std::string name = nameOf(std::string(source, size) + '\0' + entry + '\0' + target + '\0' + std::to_string(flags) + '\0'
        + std::to_string(D3D_COMPILER_VERSION));
    std::filesystem::path file;
    {
        const CheckedLock lock(door);
        if (const auto i = known.find(name); i != known.end()) return i->second.CopyTo(code);
        if (!home.empty()) file = home / (name + ".cso");
    }
    Blob b;
    if (!file.empty()) b = read(file);
    if (!b) {
        const HRESULT r = D3DCompile(source, size, nullptr, nullptr, nullptr, entry, target, flags, 0, &b, why);
        if (FAILED(r)) return r;
        if (!file.empty()) {
            // a name of its own: two threads may be doing the same one
            const auto fresh = file.parent_path() / (name + "." + std::to_string(GetCurrentThreadId()));
            std::ofstream(fresh, std::ios::binary).write(static_cast<const char*>(b->GetBufferPointer()), std::streamsize(b->GetBufferSize()));
            std::error_code e;
            if (std::filesystem::rename(fresh, file, e); e) std::filesystem::remove(fresh, e);
        }
    }
    const CheckedLock lock(door);
    known[name] = b;
    return b.CopyTo(code);
}
