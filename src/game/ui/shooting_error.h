// The shooting error of the recent shots, as the graph of the game's stats shows it. Angles in degrees.
#pragma once
#include <vector>

struct ShotError {
    float firing = 0, movement = 0;  // weapon spread and movement error of one shot
    float age = 0;  // seconds since the shot
    float total() const { return firing + movement; }
};

class ShootingErrorGraph {
public:
    static constexpr float kHistory = 5.f;  // seconds that a shot stays on the graph
    static constexpr float kMinScale = .2f, kMaxScale = 20.f;  // of the widget of the game: degrees from the bottom to the top of the graph
    static constexpr float kCurrent = .125f;  // seconds that the numbers of a shot are shown
    static constexpr size_t kMost = 128;  // shots kept, oldest dropped

    void add(float firing, float movement);
    void advance(float dt);
    void clear() { shots_.clear(); }
    bool empty() const { return shots_.empty(); }
    const std::vector<ShotError>& shots() const { return shots_; }  // oldest first
    float peak() const;  // largest total error on the graph
    float scale() const;  // top of the vertical axis: the peak itself, within the limits
    ShotError current() const;  // of a shot that has just left; zeros between shots
private:
    std::vector<ShotError> shots_;
};
