// The weapon of the player as the others see it, with its skin: what its body falls with. Nothing is read for it: it is the one the
// hands already had.
#pragma once
#include "engine/render/model.h"
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct HeldGun {
    // bones and root: in the place of the weapon, still in its idle
    struct Part {
        const Model* model = nullptr;
        const std::vector<MaterialCpu>* mat = nullptr;
        const std::vector<P<ID3D11ShaderResourceView>>* tex = nullptr;
        const std::vector<Paint>* pin = nullptr;
        const std::vector<int>* wears = nullptr;  // empty: each material is its own
        std::vector<Matrix> bones;
        Matrix root{};
    };
    std::vector<Part> parts;  // without any, the common weapon
    std::vector<std::pair<std::string, Vec3>> marks;  // bones of the common weapon, to find how it goes in the hand of a body
    std::function<void(ID3D11DeviceContext*)> glow;  // each frame: the variant, the level and the lights of the skin go on
    std::shared_ptr<const void> base, skin;  // who keeps all of that, also when another skin is chosen
};
