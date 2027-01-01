// The doors, the glass and the plates of a map: what opens with a switch and what breaks. Each round starts with the doors open, as in
// the game. Only rules and collision: whoever draws and plays reads the places and the news.
#pragma once
#include "engine/assets/map_file.h"
#include <utility>
#include <vector>

class MapParts {
public:
    enum What { Starts, Arrives, Breaks };

    struct News {
        What what;
        int part;
    };

    struct State {
        float open = 1, life = 0, wait = 0;  // open: 0 closed, 1 open; wait: seconds until the switch works
        float lever = 0;  // of the switch, from 0 to 1
        bool opening = true, gone = false, pulled = false;
    };

    void init(MapCpu& map);
    void reset();
    void step(float dt, const Vec3& feet, float radius, float height);  // the player
    int atHand(const Vec3& eye) const;  // the part whose switch is at hand; -1: none
    void use(int part);
    void damage(int part, float amount);
    float up(int part) const;
    Box box(int part) const;  // where it is now, with some room
    bool broken(int part) const { return states_[size_t(part)].gone; }
    float lever(int part) const { return states_[size_t(part)].lever; }
    Vec3 glow(int part) const;  // of what shows its life
    Vec3 lamp(int part) const;  // of the switch: green when it works
    float wait(int part) const { return states_[size_t(part)].wait; }
    size_t count() const { return states_.size(); }
    std::vector<News> takeNews() { return std::exchange(news_, {}); }
private:
    void place(size_t k);
    MapCpu* map_ = nullptr;
    std::vector<State> states_;
    std::vector<News> news_;
};
