#pragma once
#include <string>

// Headless GPU checks against independent CPU oracles. Returns the number of failures.
int run_selftest(const std::string& shader_dir);
