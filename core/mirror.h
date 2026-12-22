#pragma once

#include <string>

#include "skeleton.h"

namespace kukla {

// The name of the same part on the other side: left and right, _l and _r, sol and sag. A name
// that says nothing about its side comes back unchanged.
std::string mirrorName(const std::string& name);

// Signs that turn a movement of `bone` into the mirrored movement of `other`, which may be the
// same bone. Offsets are given in the space of the parent, so they depend on how that lies.
// Rotation and shear always change their sign, scale never does.
double mirrorSign(const Skeleton& skeleton, int bone, int other, Channel channel);

// The setup pose of the top bone of a copy that is mirrored left to right through the world
// position of the bone's root. For the bones below it, y, rotation and shear change their sign.
Bone mirroredTop(const Skeleton& skeleton, int bone, int newParent);

}  // namespace kukla
