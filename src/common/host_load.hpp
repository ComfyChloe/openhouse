// The machine the driver runs on, and how loaded it is: for the log and bug reports, where
// tracking trouble under a heavy game has to be told apart from tracking trouble.
#pragma once

#include <cstdint>
#include <string>

namespace lh::host {

// "AMD Ryzen 7 5800X3D, 16 threads, 31.9 GB RAM" (what is known).
std::string Description();

struct Load {
  bool valid = false;
  double cpuPercent = -1;          // the whole machine, since the previous Sample()
  double processCpuPercent = -1;   // this process, of the whole machine
  double memoryPercent = -1;       // physical memory in use
  double availableMb = -1;
  double processMb = -1;           // this process's resident memory
  double commitPercent = -1;       // Windows: commit charge of its limit (paging pressure)
};

// Call from one thread; the first Sample() has no CPU figures yet.
class Sampler {
 public:
  Load Sample();

 private:
  uint64_t idle_ = 0, total_ = 0, process_ = 0;
  bool have_ = false;
};

std::string Format(const Load& l);   // "CPU 92 % (openhouse 4 %), memory 81 % (2.1 GB free, openhouse 410 MB)"

}  // namespace lh::host
