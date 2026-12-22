#pragma once
// Where the heavy data lives (outside Git): OHOP_DATA at run time, else the folder baked in at configure time (<project>/data).
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

#ifndef OHOP_DATA_DEFAULT
#define OHOP_DATA_DEFAULT "data"
#endif

namespace ohop {
inline std::string data_path(const std::string& rel) {
  const char* e = std::getenv("OHOP_DATA");
  return std::string(e ? e : OHOP_DATA_DEFAULT) + "/" + rel;
}

// v3 block 7: one line per kind of missing data, the first time it is missed: what, where, what the app does instead, and how to get it.
// Later misses of the same kind (the other textures) stay quiet.
inline void report_missing_data(const std::string& kind, const std::string& detail, const char* instead) {
  static std::set<std::string> said;
  if (!said.insert(kind).second) return;
  std::fprintf(stderr, "orbit-hop: no %s (%s); %s. Run code/tools/fetch_data.sh, or set OHOP_DATA to the data folder.\n", kind.c_str(),
               detail.c_str(), instead);
}
}  // namespace ohop
