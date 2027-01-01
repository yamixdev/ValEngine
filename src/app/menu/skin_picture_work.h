#pragma once
#include <chrono>
#include <future>
#include <iterator>
#include <list>
#include <utility>

// A single CPU-only job slot. One submission attempt per frame; no queue of stale
// off-screen work and no polling wait. Consume only from the owning/render thread.
template<class Result>
class SkinPictureWork {
public:
    void beginFrame() { started_ = false; }
    bool canSubmit() const { return !started_ && !pending_.valid(); }
    template<class Work>
    bool submit(Work&& work) {
        if (!canSubmit()) return false;
        started_ = true;
        pending_ = std::async(std::launch::async, std::forward<Work>(work));
        return true;
    }
    bool ready() const {
        return pending_.valid() && pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    Result take() { return pending_.get(); }
private:
    bool started_ = false;
    std::future<Result> pending_;
};

// Stable entries in the catalog own their textures. Keep only loaded entries in
// this LRU, not every icon in the catalog. Only trim between frames.
template<class Entry>
struct SkinPictureResidency {
    std::list<Entry*> lru;
    size_t bytes = 0;
    void add(Entry& e, size_t cost) {
        lru.push_back(&e);
        e.at = std::prev(lru.end());
        e.resident = cost;
        bytes += cost;
    }
    void touch(Entry& e) { lru.splice(lru.end(), lru, e.at); }
    void drop(Entry& e) {
        if (!e.resident) return;
        lru.erase(e.at);
        bytes -= e.resident;
        e.resident = 0;
        e.discard();
    }
    // Preserve entries requested by the previous/current draw. If the working set
    // is larger than the budget, defer the missing tiles rather than continuously
    // evicting and decoding the same early rows. Smaller later tiles can still fit.
    bool fits(size_t cost, size_t budget, size_t count, unsigned long long protectSince) const {
        if (!cost || cost > budget || !count) return false;
        size_t pinnedBytes = 0, pinnedCount = 0;
        for (const Entry* e : lru) if (e->lastFrame >= protectSince) {
            pinnedBytes += e->resident;
            ++pinnedCount;
        }
        return pinnedCount < count && pinnedBytes <= budget - cost;
    }
    bool admit(size_t cost, size_t budget, size_t count, unsigned long long protectSince) {
        if (!fits(cost, budget, count, protectSince)) return false;
        for (auto i = lru.begin(); i != lru.end() && (bytes > budget - cost || lru.size() >= count);) {
            Entry* e = *i++;
            if (e->lastFrame < protectSince) drop(*e);
        }
        return true;
    }
};
