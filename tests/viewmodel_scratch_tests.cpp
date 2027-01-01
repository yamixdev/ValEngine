#include "game/weapons/viewmodel_scratch.h"
#include <cstdio>
#include <stdexcept>

struct Part {
    BoneMatrices os{};
    int tag = 0;
};

static int fails = 0;
static void check(const char* name, bool pass) {
    std::printf("%s %s\n", pass ? "ok" : "FAIL", name);
    fails += !pass;
}

int main() {
    ViewmodelScratch<Part> scratch;
    size_t capacity = 0;
    {
        auto use = scratch.acquire();
        auto& parts = use.parts();
        parts.reserve(16);
        parts.emplace_back().os[159][15] = 92;
        parts[0].tag = 11;
        for (int i = 1; i < 80; ++i) parts.emplace_back().tag = i;
        capacity = parts.capacity();
        check("growth keeps palette and stable index", parts[0].os[159][15] == 92 && parts[0].tag == 11);
        {
            auto nested = scratch.acquire();
            nested.parts().emplace_back().os[159][15] = 3;
            check("nested draw cannot alter outer palette", parts[0].os[159][15] == 92);
        }
        parts.clear(); // scope lens replaces normal parts
        check("replacement has no stale pose", parts.emplace_back().os == BoneMatrices{});
        parts[0].tag = 2;
    }
    {
        auto use = scratch.acquire();
        auto& parts = use.parts();
        check("next frame starts empty and reuses capacity", parts.empty() && parts.capacity() >= capacity);
        check("short or missing pose has zero tail", parts.emplace_back().os == BoneMatrices{} && parts[0].tag == 0);
        parts[0].os[0][12] = 7;
        check("rigid palette root only", parts[0].os[0][12] == 7 && parts[0].os[1] == Matrix{});
    }
    try {
        auto use = scratch.acquire();
        use.parts().emplace_back().tag = 5;
        throw std::runtime_error("test");
    } catch (const std::runtime_error&) {}
    {
        auto use = scratch.acquire();
        check("unwinding returns storage without stale parts", use.parts().empty() && use.parts().capacity() >= capacity);
    }
    check("no layers or active particles needs no depth copy", !viewmodelNeedsDepthSnapshot(false, false));
    check("transparent model is conservative", viewmodelNeedsDepthSnapshot(true, false));
    check("active particles are conservative", viewmodelNeedsDepthSnapshot(false, true));
    check("combined consumers remain conservative", viewmodelNeedsDepthSnapshot(true, true));
    return fails != 0;
}
