#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "skeleton.h"

namespace kukla {

struct Problem {
    bool error = false;  // Otherwise a warning.
    std::string where, message;
};

// Looks for mistakes that are valid in the format but probably not intended.
// Image paths are resolved against `folder`.
std::vector<Problem> lint(const Skeleton& skeleton, const std::filesystem::path& folder);

}  // namespace kukla
