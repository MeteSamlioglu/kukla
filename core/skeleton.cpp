#include "skeleton.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kukla {

bool Affine::invertible() const { return std::abs(determinant()) > 1e-9; }

Affine Affine::inverse() const {
    const double k = 1.0 / determinant();
    Affine r{d * k, -b * k, -c * k, a * k, 0, 0};
    r.x = -(r.a * x + r.b * y);
    r.y = -(r.c * x + r.d * y);
    return r;
}

Affine operator*(const Affine& p, const Affine& l) {
    const Vec2 origin = p.apply({l.x, l.y});
    return {p.a * l.a + p.b * l.c, p.a * l.b + p.b * l.d,
            p.c * l.a + p.d * l.c, p.c * l.b + p.d * l.d,
            origin.x, origin.y};
}

Affine Bone::local() const {
    constexpr double rad = std::numbers::pi / 180.0;
    const double xAxis = (rotation + shearX) * rad;
    const double yAxis = (rotation + 90 + shearY) * rad;
    return {std::cos(xAxis) * scaleX, std::cos(yAxis) * scaleY,
            std::sin(xAxis) * scaleX, std::sin(yAxis) * scaleY, x, y};
}

int Skeleton::find(const std::string& name) const {
    for (size_t i = 0; i < bones.size(); ++i)
        if (bones[i].name == name) return static_cast<int>(i);
    return -1;
}

const Animation* Skeleton::findAnimation(const std::string& name) const {
    for (const Animation& a : animations)
        if (a.name == name) return &a;
    return nullptr;
}

std::vector<Bone> Skeleton::pose(const Animation* animation, double time) const {
    std::vector<Bone> posed = bones;
    if (!animation) return posed;
    for (const Track& track : animation->tracks) {
        double& target = posed[track.bone].*channelMember(track.channel);
        if (isScale(track.channel)) target *= track.sample(time);
        else target += track.sample(time);
    }
    return posed;
}

const char* channelName(Channel channel) {
    static constexpr const char* names[] = {"x",      "y",      "rotation", "scaleX",
                                            "scaleY", "shearX", "shearY"};
    return names[static_cast<int>(channel)];
}

double Bone::*channelMember(Channel channel) {
    static constexpr double Bone::*members[] = {&Bone::x,      &Bone::y,      &Bone::rotation,
                                                &Bone::scaleX, &Bone::scaleY, &Bone::shearX,
                                                &Bone::shearY};
    return members[static_cast<int>(channel)];
}

double Curve::evaluate(double t) const {
    if (type == Type::Linear) return t;
    if (type == Type::Stepped) return t < 1 ? 0 : 1;
    if (t <= 0 || t >= 1) return std::clamp(t, 0.0, 1.0);
    const auto bezier = [](double p1, double p2, double s) {
        const double r = 1 - s;
        return 3 * r * r * s * p1 + 3 * r * s * s * p2 + s * s * s;
    };
    // x(s) never decreases because x1 and x2 are in [0, 1], so bisection finds s.
    double low = 0, high = 1;
    for (int i = 0; i < 40; ++i) {
        const double mid = (low + high) / 2;
        (bezier(x1, x2, mid) < t ? low : high) = mid;
    }
    return bezier(y1, y2, (low + high) / 2);
}

double Track::sample(double time) const {
    if (time <= keys.front().time) return keys.front().value;
    if (time >= keys.back().time) return keys.back().value;
    const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                                       [](double t, const Key& k) { return t < k.time; });
    const Key& a = *(next - 1);
    const double t = (time - a.time) / (next->time - a.time);
    return a.value + (next->value - a.value) * a.curve.evaluate(t);
}

const Track* Animation::find(int bone, Channel channel) const {
    for (const Track& t : tracks)
        if (t.bone == bone && t.channel == channel) return &t;
    return nullptr;
}

std::vector<Affine> worldTransforms(const std::vector<Bone>& bones) {
    std::vector<Affine> world;
    world.reserve(bones.size());
    for (const Bone& bone : bones)
        world.push_back(bone.parent < 0 ? bone.local() : world[bone.parent] * bone.local());
    return world;
}

}  // namespace kukla
