// Outbreak Bench - system / CPU information (used for the result screen and the JSON report)
#pragma once

#include "core/common.h"

namespace ob {

struct CoreInfo {
  std::string name;  // e.g. "Cortex-A78", "Oryon", "x86"
  int maxMHz = 0;    // 0 when unknown
};

struct SysInfo {
  std::string osName;            // "Android 14 (API 34)", "Windows 11 (10.0.22631)", "Linux ..."
  std::string deviceModel;       // "Pixel 8", "Contoso Laptop"
  std::string deviceVendor;      // "Google"
  std::string socVendor;         // "Qualcomm" (Android 12+ ro.soc.manufacturer) or CPU vendor
  std::string socModel;          // "SM8650"
  std::string cpuVendor;         // "GenuineIntel", "AuthenticAMD", "Qualcomm", "ARM", ...
  std::string cpuBrand;          // marketing name when available
  std::string cpuArch = OB_ARCH_NAME;
  int logicalCores = 1;
  int physicalCores = 0;         // 0 = unknown
  u64 memTotalBytes = 0;
  std::vector<CoreInfo> cores;   // per logical core (best effort)
  std::string clusterSummary;    // "1x Cortex-X4 @3.3GHz + 3x Cortex-A720 @3.0GHz + 4x Cortex-A520 @2.3GHz"
  std::string compiler;
};

const SysInfo& sysInfo();

// Peak resident memory of the process in MB (0 if unknown).
double processPeakRssMB();
// CPU time consumed by the whole process (user+kernel), seconds.
double processCpuSeconds();

}  // namespace ob
