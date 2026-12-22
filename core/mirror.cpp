#include "mirror.h"

#include <cmath>
#include <numbers>

namespace kukla {
namespace {

bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 128; }

// Replaces one whole word of a name such as arm_left_2.
bool swapWord(std::string& name, const std::string& from, const std::string& to) {
    for (size_t at = name.find(from); at != std::string::npos; at = name.find(from, at + 1)) {
        const size_t end = at + from.size();
        if ((at > 0 && letter(name[at - 1])) || (end < name.size() && letter(name[end]))) continue;
        name.replace(at, from.size(), to);
        return true;
    }
    return false;
}

}  // namespace

std::string mirrorName(const std::string& name) {
    static constexpr const char* pairs[][2] = {{"left", "right"}, {"Left", "Right"}, {"LEFT", "RIGHT"}, {"sol", "sag"},
                                               {"Sol", "Sag"},    {"sol", "sa\u011f"}, {"l", "r"},       {"L", "R"}};
    std::string result = name;
    for (const auto& pair : pairs)
        if (swapWord(result, pair[0], pair[1]) || swapWord(result, pair[1], pair[0])) return result;
    return name;
}

double mirrorSign(const Skeleton& s, int bone, int other, Channel channel) {
    if (channel == Channel::Rotation || channel == Channel::ShearX || channel == Channel::ShearY) return -1;
    if (channel != Channel::X && channel != Channel::Y) return 1;
    // Out of the first parent's space, mirrored in the world, into the second parent's space.
    const auto world = s.worldTransforms();
    Affine from = s.bones[bone].parent >= 0 ? world[s.bones[bone].parent] : Affine{};
    Affine to = s.bones[other].parent >= 0 ? world[s.bones[other].parent] : Affine{};
    if (!to.invertible()) return 1;
    from.x = from.y = to.x = to.y = 0;
    const Affine map = to.inverse() * Affine{-1, 0, 0, 1, 0, 0} * from;
    const double same = channel == Channel::X ? map.a : map.d;
    return same < 0 ? -1 : 1;
}

Bone mirroredTop(const Skeleton& s, int index, int newParent) {
    const auto world = s.worldTransforms();
    int root = index;
    while (s.bones[root].parent >= 0) root = s.bones[root].parent;
    const Affine mirror{-1, 0, 0, 1, 2 * world[root].x, 0}, flip{1, 0, 0, -1, 0, 0};
    const Affine parent = newParent >= 0 ? world[newParent] : Affine{};
    const Affine local = (parent.invertible() ? parent.inverse() : Affine{}) * mirror * world[index] * flip;
    constexpr double degrees = 180 / std::numbers::pi;
    Bone bone = s.bones[index];
    bone.parent = newParent;
    bone.x = local.x;
    bone.y = local.y;
    bone.rotation = std::atan2(local.c, local.a) * degrees;
    bone.scaleX = std::hypot(local.a, local.c);
    bone.scaleY = std::hypot(local.b, local.d);
    bone.shearX = 0;
    bone.shearY = std::remainder(std::atan2(local.d, local.b) * degrees - 90 - bone.rotation, 360);
    if (std::abs(bone.shearY) < 1e-9) bone.shearY = 0;
    return bone;
}

}  // namespace kukla
