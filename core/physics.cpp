#include "physics.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kukla {
namespace {

constexpr double kDegrees = 180 / std::numbers::pi;

// The constraints in the order of their bones, so that a chain is moved from its root on.
std::vector<int> order(const Skeleton& s) {
    std::vector<int> result(s.physics.size());
    for (size_t i = 0; i < result.size(); ++i) result[i] = static_cast<int>(i);
    std::stable_sort(result.begin(), result.end(), [&](int a, int b) { return s.physics[a].bone < s.physics[b].bone; });
    return result;
}

void turn(std::vector<Bone>& bones, const std::vector<Affine>& world, int bone, double degrees) {
    const int parent = bones[bone].parent;
    bones[bone].rotation += parent >= 0 && world[parent].determinant() < 0 ? -degrees : degrees;
}

}  // namespace

void Physics::update(const Skeleton& s, const std::vector<Bone>& animated, double seconds) {
    const bool fresh = states_.size() != s.physics.size();
    states_.resize(s.physics.size());
    std::vector<Bone> bones = animated;
    for (const int index : order(s)) {
        const PhysicsConstraint& c = s.physics[index];
        State& state = states_[index];
        const std::vector<Affine> world = worldTransforms(bones);
        const Vec2 origin{world[c.bone].x, world[c.bone].y};
        // A bone without a length still turns: its tip is taken a little way along it.
        const Vec2 rest = world[c.bone].apply({std::max(bones[c.bone].length, 1.0), 0});
        const double length = std::hypot(rest.x - origin.x, rest.y - origin.y);
        if (fresh || length < 1e-9 || !std::isfinite(seconds) || seconds < 0) {
            state = {origin, rest, rest, {}, 0};
            continue;
        }
        // Short steps of equal size, so that the result hardly depends on the frame rate.
        const int steps = seconds > 0 ? static_cast<int>(std::clamp(std::ceil(seconds * 240), 1.0, 240.0)) : 0;
        const double dt = steps ? std::min(seconds, 1.0) / steps : 0;
        const double from = std::atan2(state.rest.y - state.origin.y, state.rest.x - state.origin.x);
        const double by = std::remainder(std::atan2(rest.y - origin.y, rest.x - origin.x) - from, 2 * std::numbers::pi);
        const Vec2 step{(origin.x - state.origin.x) / std::max(steps, 1), (origin.y - state.origin.y) / std::max(steps, 1)};
        for (int i = 1; i <= steps; ++i) {
            const double t = static_cast<double>(i) / steps, angle = from + by * t;
            const Vec2 start{state.origin.x + step.x * i, state.origin.y + step.y * i};
            const Vec2 target{start.x + std::cos(angle) * length, start.y + std::sin(angle) * length};
            // Only a part of the bone's own movement throws the tip; the rest carries it along.
            state.tip.x += step.x * (1 - c.inertia);
            state.tip.y += step.y * (1 - c.inertia);
            // Gravity is measured in lengths of the bone, so big and small ones hang alike.
            state.velocity.x += ((target.x - state.tip.x) * c.stiffness - state.velocity.x * c.damping) * dt;
            state.velocity.y += ((target.y - state.tip.y) * c.stiffness - state.velocity.y * c.damping - c.gravity * length) * dt;
            state.tip.x += state.velocity.x * dt;
            state.tip.y += state.velocity.y * dt;
            // The bone keeps its length and stays within its limit.
            const double now = std::atan2(state.tip.y - start.y, state.tip.x - start.x);
            double off = std::remainder(now - angle, 2 * std::numbers::pi);
            const double limit = c.limit / kDegrees;
            const bool stopped = std::abs(off) > limit;
            off = std::clamp(off, -limit, limit);
            const Vec2 along{std::cos(angle + off), std::sin(angle + off)};
            state.tip = {start.x + along.x * length, start.y + along.y * length};
            const double outward = state.velocity.x * along.x + state.velocity.y * along.y;
            state.velocity = {state.velocity.x - along.x * outward, state.velocity.y - along.y * outward};
            if (stopped) state.velocity = {state.velocity.x * 0.5, state.velocity.y * 0.5};
            state.angle = off * kDegrees;
        }
        state.origin = origin;
        state.rest = rest;
        turn(bones, world, c.bone, state.angle * c.mix);
    }
}

void Physics::apply(const Skeleton& s, std::vector<Bone>& bones) const {
    if (states_.size() != s.physics.size()) return;
    for (const int index : order(s))
        turn(bones, worldTransforms(bones), s.physics[index].bone, states_[index].angle * s.physics[index].mix);
}

}  // namespace kukla
