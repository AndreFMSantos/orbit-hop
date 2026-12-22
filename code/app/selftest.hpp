#pragma once
#include <string>

// Headless GPU checks against independent CPU oracles. Returns the number of failures.
// the number of failed checks, or kSelftestSkipped when the data it needs is not installed
constexpr int kSelftestSkipped = -1;
int run_selftest(const std::string& shader_dir);
