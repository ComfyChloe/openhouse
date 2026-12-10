#include "host_load.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <psapi.h>
#else
#include <unistd.h>
#endif

namespace lh::host {
namespace {
#ifdef _WIN32
uint64_t Ticks(const FILETIME& f) { return uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime; }   // 100 ns
#endif
}  // namespace

std::string Description() {
  std::string cpu;
  unsigned threads = std::thread::hardware_concurrency();
  double ramGb = -1;
#ifdef _WIN32
  HKEY key;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) == ERROR_SUCCESS) {
    wchar_t name[256] = {};
    DWORD size = sizeof name - sizeof(wchar_t), type = 0;
    if (RegQueryValueExW(key, L"ProcessorNameString", nullptr, &type, reinterpret_cast<BYTE*>(name), &size) == ERROR_SUCCESS && type == REG_SZ) {
      const int n = WideCharToMultiByte(CP_UTF8, 0, name, -1, nullptr, 0, nullptr, nullptr);
      if (n > 1) { cpu.resize(size_t(n - 1)); WideCharToMultiByte(CP_UTF8, 0, name, -1, cpu.data(), n, nullptr, nullptr); }
    }
    RegCloseKey(key);
  }
  MEMORYSTATUSEX m{};
  m.dwLength = sizeof m;
  if (GlobalMemoryStatusEx(&m)) ramGb = double(m.ullTotalPhys) / (1u << 30);
#else
  std::ifstream info("/proc/cpuinfo");
  for (std::string line; std::getline(info, line);)
    if (line.rfind("model name", 0) == 0) {
      const size_t colon = line.find(':');
      if (colon != std::string::npos) cpu = line.substr(colon + 2);
      break;
    }
  const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGE_SIZE);
  if (pages > 0 && page > 0) ramGb = double(pages) * double(page) / (1u << 30);
#endif
  while (!cpu.empty() && cpu.back() == ' ') cpu.pop_back();
  std::ostringstream out;
  out << (cpu.empty() ? std::string("unknown CPU") : cpu);
  if (threads) out << ", " << threads << " threads";
  if (ramGb > 0) {
    char text[32];
    std::snprintf(text, sizeof text, ", %.1f GB RAM", ramGb);
    out << text;
  }
  return out.str();
}

Load Sampler::Sample() {
  Load l;
  uint64_t idle = 0, total = 0, process = 0;   // CPU time, any unit as long as it's the same
  bool cpuOk = false;
#ifdef _WIN32
  FILETIME fi, fk, fu;
  if (GetSystemTimes(&fi, &fk, &fu)) {
    idle = Ticks(fi);
    total = Ticks(fk) + Ticks(fu);   // kernel time includes idle
    FILETIME c, e, k, u;
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) process = Ticks(k) + Ticks(u);
    cpuOk = true;
  }
  MEMORYSTATUSEX m{};
  m.dwLength = sizeof m;
  if (GlobalMemoryStatusEx(&m)) {
    l.memoryPercent = m.dwMemoryLoad;
    l.availableMb = double(m.ullAvailPhys) / (1 << 20);
    if (m.ullTotalPageFile) l.commitPercent = 100.0 * double(m.ullTotalPageFile - m.ullAvailPageFile) / double(m.ullTotalPageFile);
  }
  PROCESS_MEMORY_COUNTERS pm{};
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm)) l.processMb = double(pm.WorkingSetSize) / (1 << 20);
#else
  {
    std::ifstream stat("/proc/stat");
    std::string cpu;
    uint64_t v[10] = {};
    if (stat >> cpu && cpu == "cpu") {
      for (auto& x : v) stat >> x;
      idle = v[3] + v[4];
      for (int i = 0; i < 8; ++i) total += v[i];   // guest time is already in user
      cpuOk = true;
    }
    std::ifstream self("/proc/self/stat");
    std::string text((std::istreambuf_iterator<char>(self)), std::istreambuf_iterator<char>());
    const size_t paren = text.rfind(')');
    if (paren != std::string::npos) {
      std::istringstream rest(text.substr(paren + 2));
      std::string field;
      uint64_t utime = 0, stime = 0;
      for (int i = 3; i <= 15 && rest >> field; ++i) {   // fields 14, 15: utime, stime (clock ticks)
        if (i == 14) utime = std::stoull(field);
        if (i == 15) stime = std::stoull(field);
      }
      process = utime + stime;
    }
  }
  {
    std::ifstream mem("/proc/meminfo");
    double totalKb = 0, availKb = -1;
    std::string key;
    double value;
    std::string unit;
    while (mem >> key >> value >> unit) {
      if (key == "MemTotal:") totalKb = value;
      if (key == "MemAvailable:") availKb = value;
    }
    if (totalKb > 0 && availKb >= 0) {
      l.memoryPercent = 100.0 * (totalKb - availKb) / totalKb;
      l.availableMb = availKb / 1024;
    }
    std::ifstream statm("/proc/self/statm");
    uint64_t size = 0, resident = 0;
    if (statm >> size >> resident) l.processMb = double(resident) * double(sysconf(_SC_PAGE_SIZE)) / (1 << 20);
  }
#endif
  if (cpuOk && have_ && total > total_) {
    const double dt = double(total - total_);
    l.cpuPercent = 100.0 * (1.0 - double(idle - idle_) / dt);
    // Both over all CPUs in the same unit (Windows: 100 ns; Linux: clock ticks).
    l.processCpuPercent = 100.0 * double(process - process_) / dt;
  }
  if (cpuOk) { idle_ = idle; total_ = total; process_ = process; have_ = true; }
  l.valid = true;
  return l;
}

std::string Format(const Load& l) {
  if (!l.valid) return "unknown";
  char text[256];
  int n = 0;
  if (l.cpuPercent >= 0) n += std::snprintf(text + n, sizeof text - n, "CPU %.0f %% (openhouse %.1f %%), ", l.cpuPercent, l.processCpuPercent);
  n += std::snprintf(text + n, sizeof text - n, "memory %.0f %% (%.1f GB free, openhouse %.0f MB)", l.memoryPercent,
                     l.availableMb / 1024, l.processMb);
  if (l.commitPercent >= 0) std::snprintf(text + n, sizeof text - n, ", commit %.0f %%", l.commitPercent);
  return text;
}

}  // namespace lh::host
