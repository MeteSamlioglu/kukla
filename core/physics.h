#pragma once

#include <vector>

#include "skeleton.h"

namespace kukla {

// Runs the physics constraints of one character: soft bones that lag behind and swing. The
// animated pose is where they want to be. Works on finished poses, after animation and IK.
class Physics {
public:
    // Advances by `seconds` towards this pose. The first call, or one after reset(), starts at rest.
    void update(const Skeleton& skeleton, const std::vector<Bone>& bones, double seconds);
    // Turns the bones of a pose by what the last update found.
    void apply(const Skeleton& skeleton, std::vector<Bone>& bones) const;
    // Forgets all movement, for example after the character was put somewhere else.
    void reset() { states_.clear(); }

private:
    struct State {
        Vec2 origin, rest;       // Of the animated bone: where it starts, and its tip.
        Vec2 tip, velocity;      // The tip that is thrown around.
        double angle = 0;        // How far the bone is turned, in degrees in the world.
    };
    std::vector<State> states_;  // One per constraint.
};

}  // namespace kukla
