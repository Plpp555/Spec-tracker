#include "core/sysinfo.h"

#include <map>

#include "core/jobs.h"

#if defined(OB_WINDOWS)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <intrin.h>
#else
#include <sys/resource.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#if defined(OB_ANDROID)
#include <sys/system_properties.h>
#endif
#if defined(OB_ARCH_X86)
#include <cpuid.h>
#endif
#endif

namespace ob {

namespace {

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r')) b--;
  return s.substr(a, b - a);
}

[[maybe_unused]] std::string readFirstLine(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) return std::string();
  char buf[512];
  std::string r;
  if (fgets(buf, sizeof(buf), f)) r = trim(buf);
  fclose(f);
  return r;
}

#if defined(OB_ARCH_X86)
void x86Cpuid(u32 leaf, u32 sub, u32 out[4]) {
#if defined(_MSC_VER)
  int r[4];
  __cpuidex(r, (int)leaf, (int)sub);
  for (int i = 0; i < 4; i++) out[i] = (u32)r[i];
#else
  __cpuid_count(leaf, sub, out[0], out[1], out[2], out[3]);
#endif
}
void x86Identify(std::string& vendor, std::string& brand) {
  u32 r[4];
  x86Cpuid(0, 0, r);
  char v[13];
  std::memcpy(v, &r[1], 4);
  std::memcpy(v + 4, &r[3], 4);
  std::memcpy(v + 8, &r[2], 4);
  v[12] = 0;
  vendor = v;
  u32 maxExt;
  x86Cpuid(0x80000000u, 0, r);
  maxExt = r[0];
  if (maxExt >= 0x80000004u) {
    char b[49];
    for (u32 i = 0; i < 3; i++) {
      x86Cpuid(0x80000002u + i, 0, r);
      std::memcpy(b + i * 16, r, 16);
    }
    b[48] = 0;
    brand = trim(b);
  }
}
#endif

#if !defined(OB_WINDOWS)
const char* armImplementer(int id) {
  switch (id) {
    case 0x41: return "ARM";
    case 0x42: return "Broadcom";
    case 0x43: return "Cavium";
    case 0x46: return "Fujitsu";
    case 0x48: return "HiSilicon";
    case 0x4e: return "NVIDIA";
    case 0x50: return "Ampere/APM";
    case 0x51: return "Qualcomm";
    case 0x53: return "Samsung";
    case 0x56: return "Marvell";
    case 0x61: return "Apple";
    case 0x69: return "Intel";
    case 0xc0: return "Ampere";
    default: return "Unknown";
  }
}
[[maybe_unused]] std::string armPartName(int impl, int part) {
  char buf[48];
  if (impl == 0x41) {
    switch (part) {
      case 0xd03: return "Cortex-A53";
      case 0xd04: return "Cortex-A35";
      case 0xd05: return "Cortex-A55";
      case 0xd07: return "Cortex-A57";
      case 0xd08: return "Cortex-A72";
      case 0xd09: return "Cortex-A73";
      case 0xd0a: return "Cortex-A75";
      case 0xd0b: return "Cortex-A76";
      case 0xd0c: return "Neoverse-N1";
      case 0xd0d: return "Cortex-A77";
      case 0xd41: return "Cortex-A78";
      case 0xd42: return "Cortex-A78AE";
      case 0xd44: return "Cortex-X1";
      case 0xd46: return "Cortex-A510";
      case 0xd47: return "Cortex-A710";
      case 0xd48: return "Cortex-X2";
      case 0xd4a: return "Neoverse-E1";
      case 0xd4b: return "Cortex-A78C";
      case 0xd4c: return "Cortex-X1C";
      case 0xd4d: return "Cortex-A715";
      case 0xd4e: return "Cortex-X3";
      case 0xd80: return "Cortex-A520";
      case 0xd81: return "Cortex-A720";
      case 0xd82: return "Cortex-X4";
      case 0xd87: return "Cortex-A725";
      case 0xd85: return "Cortex-X925";
      case 0xd8e: return "Cortex-A730";
      default: break;
    }
  }
  if (impl == 0x51 && part == 0x001) return "Oryon";
  snprintf(buf, sizeof(buf), "%s 0x%x", armImplementer(impl), part);
  return buf;
}
#endif

}  // namespace

static std::string compilerString() {
#if defined(__clang__)
  return "clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__);
#elif defined(__GNUC__)
  return "gcc " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__);
#elif defined(_MSC_VER)
  return "msvc " + std::to_string(_MSC_VER);
#else
  return "unknown";
#endif
}

static void buildClusterSummary(SysInfo& s) {
  // group identical (name, freq) cores
  std::vector<std::pair<std::string, int>> order;
  std::map<std::pair<std::string, int>, int> cnt;
  for (auto& c : s.cores) {
    auto key = std::make_pair(c.name, c.maxMHz);
    if (!cnt.count(key)) order.push_back(key);
    cnt[key]++;
  }
  std::string out;
  // sort: highest frequency first
  std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  for (auto& k : order) {
    if (!out.empty()) out += " + ";
    out += std::to_string(cnt[k]) + "x " + k.first;
    if (k.second > 0) {
      char b[32];
      snprintf(b, sizeof(b), " @%.2fGHz", k.second / 1000.0);
      out += b;
    }
  }
  s.clusterSummary = out;
}

#if defined(OB_WINDOWS)
static std::string regString(HKEY root, const char* path, const char* name) {
  HKEY k;
  if (RegOpenKeyExA(root, path, 0, KEY_READ, &k) != ERROR_SUCCESS) return std::string();
  char buf[256];
  DWORD sz = sizeof(buf) - 1, type = 0;
  std::string r;
  if (RegQueryValueExA(k, name, nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS && type == REG_SZ) {
    buf[sz < sizeof(buf) ? sz : sizeof(buf) - 1] = 0;
    r = trim(buf);
  }
  RegCloseKey(k);
  return r;
}
static DWORD regDword(HKEY root, const char* path, const char* name) {
  HKEY k;
  if (RegOpenKeyExA(root, path, 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
  DWORD v = 0, sz = sizeof(v), type = 0;
  if (RegQueryValueExA(k, name, nullptr, &type, (LPBYTE)&v, &sz) != ERROR_SUCCESS || type != REG_DWORD) v = 0;
  RegCloseKey(k);
  return v;
}

static SysInfo gatherSysInfo() {
  SysInfo s;
  s.logicalCores = availableLogicalCores();
  // OS version
  typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOW*);
  OSVERSIONINFOW vi = {};
  vi.dwOSVersionInfoSize = sizeof(vi);
  auto rtl = (RtlGetVersionFn)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion");
  if (rtl) rtl(&vi);
  char buf[96];
  snprintf(buf, sizeof(buf), "Windows %s (%lu.%lu.%lu)", vi.dwBuildNumber >= 22000 ? "11" : "10", vi.dwMajorVersion, vi.dwMinorVersion,
           vi.dwBuildNumber);
  s.osName = buf;
  MEMORYSTATUSEX ms = {};
  ms.dwLength = sizeof(ms);
  if (GlobalMemoryStatusEx(&ms)) s.memTotalBytes = ms.ullTotalPhys;
  s.deviceVendor = regString(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemManufacturer");
  s.deviceModel = regString(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemProductName");
  s.cpuBrand = regString(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "ProcessorNameString");
  s.cpuVendor = regString(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", "VendorIdentifier");
#if defined(OB_ARCH_X86)
  { std::string v, b; x86Identify(v, b); if (s.cpuVendor.empty()) s.cpuVendor = v; if (s.cpuBrand.empty()) s.cpuBrand = b; }
#endif
  s.socVendor = s.cpuVendor;
  // physical cores
  DWORD len = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
  if (len) {
    std::vector<u8> mem(len);
    if (GetLogicalProcessorInformationEx(RelationProcessorCore, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)mem.data(), &len)) {
      int n = 0;
      for (DWORD off = 0; off < len;) {
        auto* p = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(mem.data() + off);
        n++;
        off += p->Size;
      }
      s.physicalCores = n;
    }
  }
  for (int i = 0; i < s.logicalCores; i++) {
    char path[160];
    snprintf(path, sizeof(path), "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\%d", i);
    CoreInfo c;
    c.maxMHz = (int)regDword(HKEY_LOCAL_MACHINE, path, "~MHz");
    c.name = s.cpuBrand.empty() ? std::string(OB_ARCH_NAME) : s.cpuBrand;
    s.cores.push_back(c);
  }
  s.compiler = compilerString();
  buildClusterSummary(s);
  return s;
}

double processPeakRssMB() {
  PROCESS_MEMORY_COUNTERS pmc = {};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) return pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
  return 0.0;
}
double processCpuSeconds() {
  FILETIME c, e, k, u;
  if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0.0;
  auto ft = [](FILETIME f) { return (double)(((u64)f.dwHighDateTime << 32) | f.dwLowDateTime) * 1e-7; };
  return ft(k) + ft(u);
}

#else  // Linux / Android

[[maybe_unused]] static std::string androidProp(const char* key) {
#if defined(OB_ANDROID)
  char v[PROP_VALUE_MAX] = {0};
  if (__system_property_get(key, v) > 0) return v;
#else
  (void)key;
#endif
  return std::string();
}

static SysInfo gatherSysInfo() {
  SysInfo s;
  s.logicalCores = availableLogicalCores();
  s.compiler = compilerString();
  long pages = sysconf(_SC_PHYS_PAGES), psz = sysconf(_SC_PAGESIZE);
  if (pages > 0 && psz > 0) s.memTotalBytes = (u64)pages * (u64)psz;

#if defined(OB_ANDROID)
  s.osName = "Android " + androidProp("ro.build.version.release") + " (API " + androidProp("ro.build.version.sdk") + ")";
  s.deviceVendor = androidProp("ro.product.manufacturer");
  s.deviceModel = androidProp("ro.product.model");
  s.socVendor = androidProp("ro.soc.manufacturer");
  s.socModel = androidProp("ro.soc.model");
  if (s.socModel.empty()) s.socModel = androidProp("ro.board.platform");
  if (s.socModel.empty()) s.socModel = androidProp("ro.hardware");
#else
  struct utsname u;
  if (uname(&u) == 0) s.osName = std::string(u.sysname) + " " + u.release;
  s.deviceModel = readFirstLine("/sys/devices/virtual/dmi/id/product_name");
  s.deviceVendor = readFirstLine("/sys/devices/virtual/dmi/id/sys_vendor");
#endif

  // /proc/cpuinfo
  std::vector<int> impl, part;
  std::string hardware, modelName;
  if (FILE* f = fopen("/proc/cpuinfo", "rb")) {
    char line[512];
    int curImpl = -1, curPart = -1;
    while (fgets(line, sizeof(line), f)) {
      std::string l = line;
      size_t c = l.find(':');
      if (c == std::string::npos) continue;
      std::string k = trim(l.substr(0, c)), v = trim(l.substr(c + 1));
      if (k == "processor") {
        if (curImpl >= 0 || curPart >= 0) {
          impl.push_back(curImpl);
          part.push_back(curPart);
        }
        curImpl = curPart = -1;
      } else if (k == "CPU implementer") {
        curImpl = (int)strtol(v.c_str(), nullptr, 0);
      } else if (k == "CPU part") {
        curPart = (int)strtol(v.c_str(), nullptr, 0);
      } else if (k == "Hardware") {
        hardware = v;
      } else if (k == "model name" && modelName.empty()) {
        modelName = v;
      }
    }
    if (curImpl >= 0 || curPart >= 0) {
      impl.push_back(curImpl);
      part.push_back(curPart);
    }
    fclose(f);
  }
#if defined(OB_ARCH_X86)
  { std::string v, b; x86Identify(v, b); s.cpuVendor = v; s.cpuBrand = b.empty() ? modelName : b; }
  if (s.socVendor.empty()) s.socVendor = s.cpuVendor;
#else
  if (!impl.empty() && impl[0] >= 0) s.cpuVendor = armImplementer(impl[0]);
  s.cpuBrand = !hardware.empty() ? hardware : (!s.socModel.empty() ? s.socModel : modelName);
  if (s.socVendor.empty()) s.socVendor = s.cpuVendor;
#endif

  int n = s.logicalCores;
  // On Linux with affinity restrictions the cpu index list is not 0..n-1, so read the total count too.
  long total = sysconf(_SC_NPROCESSORS_CONF);
  if (total > n && total < 512) n = (int)total;
  for (int i = 0; i < n; i++) {
    CoreInfo c;
    char path[128];
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
    std::string fr = readFirstLine(path);
    if (!fr.empty()) c.maxMHz = (int)(strtol(fr.c_str(), nullptr, 10) / 1000);
#if defined(OB_ARCH_X86)
    c.name = s.cpuBrand.empty() ? "x86" : s.cpuBrand;
#else
    if ((size_t)i < impl.size() && impl[i] >= 0)
      c.name = armPartName(impl[i], part[i]);
    else
      c.name = OB_ARCH_NAME;
#endif
    s.cores.push_back(c);
  }
#if defined(OB_ARCH_X86)
  // x86: a single summary line is more useful than N identical entries
  if (!s.cores.empty()) {
    int maxF = 0;
    for (auto& c : s.cores) maxF = std::max(maxF, c.maxMHz);
    for (auto& c : s.cores) c.maxMHz = maxF;
  }
#endif
  buildClusterSummary(s);
  return s;
}

double processPeakRssMB() {
  struct rusage ru;
  if (getrusage(RUSAGE_SELF, &ru) == 0) return ru.ru_maxrss / 1024.0;  // kB on Linux/Android
  return 0.0;
}
double processCpuSeconds() {
  struct timespec ts;
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0) return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
  return 0.0;
}
#endif

const SysInfo& sysInfo() {
  static SysInfo s = gatherSysInfo();
  return s;
}

}  // namespace ob
