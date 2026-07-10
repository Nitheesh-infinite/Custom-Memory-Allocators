// mdriver.cpp
//
// Drives a custom allocator against "trace" files and reports space
// utilization, throughput, and a performance index
//
//      P = w * U + (1 - w) * min(1, T / T_libc)     (w = 0.5)
//
// Trace format (one op per line; '#' lines and blank lines ignored):
//      a <id> <size>     allocate <size> bytes under <id>
//      f <id>            free the block under <id>
//
// Flags: -f <file> | -t <dir>   -B -W -P -F -S   -l -v -V -g -h
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include <sys/types.h>
#include <dirent.h>
#include <sys/stat.h>
#include "allocator.hpp"
#include "fixed_aligned_allocator.hpp"
#include "memlib.hpp"
#include "packed_allocator.hpp"
#include "simple_allocator.hpp"
#include "smart_allocator.hpp"
#include "wrapped_allocator.hpp"

namespace {

constexpr std::size_t kUtilFloor = 40 * 1024;  // 40 KB floor
constexpr double kWeight = 0.5;

struct Op {
  char type;         // 'a' or 'f'
  long id;
  std::size_t size;  // alloc only
};

struct Trace {
  std::string name;
  std::vector<Op> ops;
  long max_id = -1;
};

struct Result {
  double util = 0.0;
  double throughput = 0.0;
  bool ok = true;
  std::size_t errors = 0;
};

bool g_verbose = false;
bool g_extra_verbose = false;

double now_sec() {
  using clock = std::chrono::steady_clock;
  return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

unsigned char payload_byte(long id, std::size_t offset) {
  return static_cast<unsigned char>((id * 131 + offset * 17 + 0xa5) & 0xff);
}

void fill_payload(void* p, std::size_t size, long id) {
  auto* bytes = static_cast<unsigned char*>(p);
  for (std::size_t i = 0; i < size; ++i) {
    bytes[i] = payload_byte(id, i);
  }
}

bool check_payload(const void* p, std::size_t size, long id) {
  const auto* bytes = static_cast<const unsigned char*>(p);
  for (std::size_t i = 0; i < size; ++i) {
    if (bytes[i] != payload_byte(id, i)) {
      return false;
    }
  }
  return true;
}

bool ranges_overlap(const void* a, std::size_t a_size, const void* b,
                    std::size_t b_size) {
  auto a_begin = reinterpret_cast<std::uintptr_t>(a);
  auto b_begin = reinterpret_cast<std::uintptr_t>(b);
  auto a_end = a_begin + a_size;
  auto b_end = b_begin + b_size;
  return a_begin < b_end && b_begin < a_end;
}

void report_error(Result& r, const Allocator& a, const char* message,
                  std::size_t op_index, long id) {
  r.ok = false;
  ++r.errors;
  if (g_extra_verbose) {
    std::fprintf(stderr, "  [%s] %s at op %zu (id=%ld)\n", a.name(), message,
                 op_index, id);
  }
}

bool read_trace(const std::string& path, Trace& t) {
  std::ifstream in(path);
  if (!in) {
    std::fprintf(stderr, "ERROR: cannot open trace '%s'\n", path.c_str());
    return false;
  }
  size_t last_slash = path.find_last_of("/\\");
  t.name = (last_slash == std::string::npos) ? path : path.substr(last_slash + 1);

  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ss(line);
    char c;
    ss >> c;
    Op op{};
    if (c == 'a' || c == 'A') {
      if (!(ss >> op.id >> op.size)) continue;
      op.type = 'a';
    } else if (c == 'f' || c == 'F') {
      if (!(ss >> op.id)) continue;
      op.type = 'f';
      op.size = 0;
    } else {
      continue;
    }
    if (op.id < 0) {
      std::fprintf(stderr, "WARNING: ignoring negative id in '%s'\n",
                   path.c_str());
      continue;
    }
    t.ops.push_back(op);
    if (op.id > t.max_id) t.max_id = op.id;
  }
  return true;
}

Result run_trace(const Trace& t, Allocator& a, MemLib& mem) {
  Result r;
  std::vector<void*> ptrs(t.max_id + 1, nullptr);
  std::vector<std::size_t> szs(t.max_id + 1, 0);

  mem.reset();
  if (!a.init()) {
    std::fprintf(stderr, "ERROR: %s init failed\n", a.name());
    r.ok = false;
    return r;
  }

  std::size_t cur_M = 0, peak_M = 0, peak_H = 0;

  double start = now_sec();
  for (std::size_t i = 0; i < t.ops.size(); ++i) {
    const Op& op = t.ops[i];
    if (op.type == 'a') {
      if (ptrs[op.id] != nullptr) {
        report_error(r, a, "allocate reused a live id", i, op.id);
        continue;
      }

      void* p = a.allocate(op.size);
      if (p == nullptr) {
        report_error(r, a, "allocate returned nullptr", i, op.id);
        continue;
      }

      auto addr = reinterpret_cast<std::uintptr_t>(p);
      auto heap_lo = reinterpret_cast<std::uintptr_t>(mem.heap_lo());
      auto heap_end = reinterpret_cast<std::uintptr_t>(mem.heap_hi()) + 1;
      bool valid = true;

      if ((addr & (align::kAlignment - 1)) != 0) {
        report_error(r, a, "returned pointer is not 8-byte aligned", i, op.id);
        valid = false;
      }
      if (addr < heap_lo || addr + op.size < addr || addr + op.size > heap_end) {
        report_error(r, a, "returned block is outside the heap", i, op.id);
        valid = false;
      }
      for (long id = 0; id <= t.max_id; ++id) {
        if (ptrs[id] != nullptr && ranges_overlap(p, op.size, ptrs[id], szs[id])) {
          report_error(r, a, "returned block overlaps a live block", i, op.id);
          valid = false;
          break;
        }
      }

      if (!valid) {
        continue;
      }

      fill_payload(p, op.size, op.id);
      ptrs[op.id] = p;
      szs[op.id] = op.size;
      cur_M += op.size;
      peak_M = std::max(peak_M, cur_M);
    } else {
      if (op.id <= t.max_id && ptrs[op.id] != nullptr) {
        if (!check_payload(ptrs[op.id], szs[op.id], op.id)) {
          report_error(r, a, "payload was corrupted before free", i, op.id);
        }
        a.deallocate(ptrs[op.id]);
        cur_M -= szs[op.id];
        ptrs[op.id] = nullptr;
      } else {
        report_error(r, a, "free used an id with no live allocation", i, op.id);
      }
    }
    peak_H = std::max(peak_H, mem.heapsize());
  }
  double elapsed = now_sec() - start;

  for (long id = 0; id <= t.max_id; ++id) {
    if (ptrs[id] != nullptr && !check_payload(ptrs[id], szs[id], id)) {
      report_error(r, a, "payload was corrupted at end of trace", t.ops.size(),
                   id);
    }
  }

  std::size_t num = std::max(peak_M, kUtilFloor);
  std::size_t den = std::max(peak_H, kUtilFloor);
  r.util = static_cast<double>(num) / static_cast<double>(den);
  r.throughput = elapsed > 0 ? t.ops.size() / elapsed : 0.0;
  return r;
}

double run_libc(const Trace& t) {
  std::vector<void*> ptrs(t.max_id + 1, nullptr);
  double start = now_sec();
  for (const Op& op : t.ops) {
    if (op.type == 'a') {
      ptrs[op.id] = std::malloc(op.size);
    } else if (op.id <= t.max_id) {
      std::free(ptrs[op.id]);
      ptrs[op.id] = nullptr;
    }
  }
  double elapsed = now_sec() - start;
  for (void* p : ptrs) std::free(p);
  return elapsed > 0 ? t.ops.size() / elapsed : 0.0;
}

void usage(const char* prog) {
  std::printf(
      "Usage: %s [-f file | -t dir] [-B -W -P -F -S] [-l] [-v] [-V] [-g]\n",
      prog);
}

}  // namespace

int main(int argc, char** argv) {
  std::string file, dir = "./traces";
  bool have_file = false, use_libc = false;
  std::vector<char> flags;  // selected allocator flags

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "-f" && i + 1 < argc) {
      file = argv[++i];
      have_file = true;
    } else if (arg == "-t" && i + 1 < argc) {
      dir = argv[++i];
    } else if (arg == "-l") {
      use_libc = true;
    } else if (arg == "-v") {
      g_verbose = true;
    } else if (arg == "-V") {
      g_verbose = g_extra_verbose = true;
    } else if (arg == "-g") {
      // autograder summary requested; accepted
    } else if (arg == "-h") {
      usage(argv[0]);
      return 0;
    } else if (arg.size() == 2 && arg[0] == '-') {
      flags.push_back(arg[1]);
    }
  }
  if (flags.empty()) flags.push_back('B');  // default: simple

  MemLib mem;

  // Factory: flag -> allocator instance.
  auto make = [&](char f) -> std::unique_ptr<Allocator> {
    switch (f) {
      case 'B': return std::make_unique<SimpleAllocator>(mem);
      case 'W': return std::make_unique<WrappedAllocator>(mem);
      case 'P': return std::make_unique<PackedAllocator>(mem);
      case 'F': return std::make_unique<FixedAlignedAllocator>(mem);
      case 'S': return std::make_unique<SmartAllocator>(mem);
      default: return nullptr;
    }
  };

  // Gather traces.
  std::vector<std::string> paths;
  if (have_file) {
    paths.push_back(file);
  } else {
    DIR* dp = opendir(dir.c_str());
    if (dp != nullptr) {
      struct dirent* entry;
      while ((entry = readdir(dp)) != nullptr) {
        std::string name = entry->d_name;
        if (name == "." || name == "..") {
          continue;
        }
        std::string full_path = dir + "/" + name;
        struct stat st;
        if (stat(full_path.c_str(), &st) == 0) {
          if (st.st_mode & S_IFREG) {
            paths.push_back(full_path);
          }
        }
      }
      closedir(dp);
      std::sort(paths.begin(), paths.end());
    }
    if (paths.empty()) {
      std::fprintf(stderr, "No trace files found in '%s'.\n", dir.c_str());
      return 1;
    }
  }

  std::printf("%-22s %-14s %8s %12s %8s\n", "trace", "allocator", "util%",
              "Kops/sec", "index");
  std::printf(
      "------------------------------------------------------------------------"
      "\n");

  double sum_index = 0.0;
  int count = 0;

  for (const std::string& path : paths) {
    Trace t;
    if (!read_trace(path, t) || t.ops.empty()) continue;

    double t_libc = run_libc(t);

    for (char f : flags) {
      auto alloc = make(f);
      if (!alloc) continue;
      Result r = run_trace(t, *alloc, mem);
      double rel = (t_libc > 0) ? std::min(1.0, r.throughput / t_libc) : 1.0;
      double index = r.ok ? kWeight * r.util + (1.0 - kWeight) * rel : 0.0;
      sum_index += index;
      ++count;
      std::printf("%-22s %-14s %7.1f%% %12.1f %8.3f%s\n", t.name.c_str(),
                  alloc->name(), r.util * 100.0, r.throughput / 1000.0, index,
                  r.ok ? "" : "  (failed)");
    }

    if (use_libc) {
      std::printf("%-22s %-14s %8s %12.1f %8s\n", t.name.c_str(), "libc", "-",
                  t_libc / 1000.0, "-");
    }
  }

  if (count > 0) {
    std::printf(
        "--------------------------------------------------------------------"
        "----\n");
    std::printf("mean performance index: %.3f over %d run(s)\n",
                sum_index / count, count);
  }
  return 0;
}
