#pragma once

#include <string>
#include <vector>

namespace kukla {

struct Vec2 {
    double x = 0, y = 0;
};

// 2D affine transform. (a, c) is the X axis, (b, d) the Y axis. Y points up.
struct Affine {
    double a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;

    Vec2 apply(Vec2 p) const { return {a * p.x + b * p.y + x, c * p.x + d * p.y + y}; }
    double determinant() const { return a * d - b * c; }
    bool invertible() const;
    Affine inverse() const;  // Requires invertible().
};

Affine operator*(const Affine& parent, const Affine& local);

// Setup pose of one bone, relative to its parent. Angles are in degrees.
struct Bone {
    std::string name;
    int parent = -1;  // Index into Skeleton::bones, -1 for a root.
    double length = 0;
    double x = 0, y = 0;
    double rotation = 0;
    double scaleX = 1, scaleY = 1;
    double shearX = 0, shearY = 0;

    Affine local() const;
};

// Invariant: a parent always comes before its children in `bones`.
struct Skeleton {
    std::vector<Bone> bones;

    int find(const std::string& name) const;  // -1 when missing.
    std::vector<Affine> worldTransforms() const;
};

}  // namespace kukla
