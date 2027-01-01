#pragma once
#include "engine/render/skeleton.h"
#include <vector>

// Keep capacity between draws, but never let a nested draw (or another weapon) clear a live draw's parts.
// A lease owns its vector until all synchronous layer callbacks have finished. No model/package pointers survive it.
template <class Part> class ViewmodelScratch {
public:
    class Lease {
    public:
        explicit Lease(ViewmodelScratch& cache) : cache_(cache) { parts_.swap(cache_.spare_); }
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        ~Lease() {
            parts_.clear();
            // A nested lease may have returned a larger buffer while this one was active.
            if (parts_.capacity() > cache_.spare_.capacity()) parts_.swap(cache_.spare_);
        }
        std::vector<Part>& parts() { return parts_; }
    private:
        ViewmodelScratch& cache_;
        std::vector<Part> parts_;
    };
    Lease acquire() { return Lease(*this); }
private:
    std::vector<Part> spare_;
};

// Unknown/custom shaders remain on the old path. An active effect is conservative: it may use depth in
// either shader stage, stencil, or callbacks. Only omit the depth copy if no consumer can draw at all.
constexpr bool viewmodelNeedsDepthSnapshot(bool modelLayers, bool activeParticles) {
    return modelLayers || activeParticles;
}
