#pragma once
// Half-RGB OpenEXR reader for ohop::sky::Skymap (tinyexr + miniz, compiled into ohop_exr).
// Derived from black-hole-sim core/src/exr_loader.cpp (2026-11-23): only the reader was kept.
#include <string>

#include "skymap.hpp"

namespace ohop::sky {
bool load_exr_half(const std::string& path, Skymap& out, std::string* err = nullptr);
}
