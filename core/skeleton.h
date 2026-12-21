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

// Animatable bone properties. Key values are relative to the setup pose:
// scale is a factor, everything else is an offset.
enum class Channel { X, Y, Rotation, ScaleX, ScaleY, ShearX, ShearY };
inline constexpr Channel kChannels[] = {Channel::X,      Channel::Y,      Channel::Rotation,
                                        Channel::ScaleX, Channel::ScaleY, Channel::ShearX,
                                        Channel::ShearY};
const char* channelName(Channel channel);
double Bone::*channelMember(Channel channel);
inline bool isScale(Channel c) { return c == Channel::ScaleX || c == Channel::ScaleY; }

// Shape of the interpolation from one key to the next.
struct Curve {
    enum class Type { Linear, Stepped, Bezier };
    Type type = Type::Linear;
    // Bezier handles in the unit square, from (0,0) to (1,1). x1 and x2 are in [0, 1].
    double x1 = 0.25, y1 = 0, x2 = 0.75, y2 = 1;

    double evaluate(double t) const;  // t in [0, 1].
};

struct Key {
    double time = 0;
    double value = 0;
    Curve curve;
};

struct Track {
    int bone = 0;
    Channel channel = Channel::Rotation;
    std::vector<Key> keys;  // Sorted by time, never empty, no two at the same time.

    double sample(double time) const;  // Holds the first and last key outside their range.
};

struct Animation {
    std::string name;
    double duration = 1;  // Seconds. No key lies after it.
    std::vector<Track> tracks;

    const Track* find(int bone, Channel channel) const;
};

// Requires every parent to come before its children.
std::vector<Affine> worldTransforms(const std::vector<Bone>& bones);

// Invariant: a parent always comes before its children in `bones`.
struct Skeleton {
    std::vector<Bone> bones;
    std::vector<Animation> animations;

    int find(const std::string& name) const;  // -1 when missing.
    const Animation* findAnimation(const std::string& name) const;
    // Bones with the animation applied; the setup pose when `animation` is null.
    std::vector<Bone> pose(const Animation* animation, double time) const;
    std::vector<Affine> worldTransforms() const { return kukla::worldTransforms(bones); }
};

}  // namespace kukla
