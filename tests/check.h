#pragma once
#include <cmath>
#include <iostream>

inline int failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { ++failures; std::cerr << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-6)
#define CHECK_THROWS(expr) \
    do { bool threw = false; try { expr; } catch (const std::exception&) { threw = true; } CHECK(threw && #expr); } while (0)
