// Outbreak Bench - file system helpers: all paths inside the program are UTF-8 strings; on Windows they must be converted
// to wide paths before they reach the C++ file APIs (otherwise a user name with Japanese characters breaks the data folder).
#pragma once

#include <filesystem>
#include <string>

#include "core/common.h"

namespace ob {

inline std::filesystem::path pathFromUtf8(const std::string& s) {
#if defined(OB_WINDOWS)
  return std::filesystem::u8path(s);
#else
  return std::filesystem::path(s);
#endif
}

}  // namespace ob
