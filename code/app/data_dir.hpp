#pragma once
// Where the heavy data lives (outside Git): OHOP_DATA at run time, else the folder baked in at configure time (<project>/data).
#include <cstdlib>
#include <string>

#ifndef OHOP_DATA_DEFAULT
#define OHOP_DATA_DEFAULT "data"
#endif

namespace ohop {
inline std::string data_path(const std::string& rel) {
  const char* e = std::getenv("OHOP_DATA");
  return std::string(e ? e : OHOP_DATA_DEFAULT) + "/" + rel;
}
}  // namespace ohop
