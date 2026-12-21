#include "skeleton.h"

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

std::vector<Affine> Skeleton::worldTransforms() const {
    std::vector<Affine> world;
    world.reserve(bones.size());
    for (const Bone& bone : bones)
        world.push_back(bone.parent < 0 ? bone.local() : world[bone.parent] * bone.local());
    return world;
}

}  // namespace kukla
