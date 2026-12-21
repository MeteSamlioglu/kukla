#pragma once
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>

inline int failures = 0;

// A new file name on every call, so that test runs can overlap.
inline std::filesystem::path tempFile() {
    static int count = 0;
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ("kukla_test_" + std::to_string(now) + "_" + std::to_string(count++) + ".json");
}
#define CHECK(cond) \
    do { if (!(cond)) { ++failures; std::cerr << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-6)
#define CHECK_THROWS(expr) \
    do { bool threw = false; try { expr; } catch (const std::exception&) { threw = true; } CHECK(threw && #expr); } while (0)
