// memlib.cpp
#include "memlib.hpp"

#include <cstdio>
#include <cstdlib>

namespace {
// Maximum size of the simulated heap: 256 MiB. Plenty for the traces.
constexpr std::size_t kMaxHeap = static_cast<std::size_t>(1) << 28;
}  // namespace

MemLib::MemLib() {
  start_ = static_cast<char*>(std::malloc(kMaxHeap));
  if (start_ == nullptr) {
    std::fprintf(stderr, "ERROR: MemLib out of memory.\n");
    std::exit(1);
  }
  max_ = start_ + kMaxHeap;
  brk_ = start_;
}

MemLib::~MemLib() { std::free(start_); }

void MemLib::reset() { brk_ = start_; }

void* MemLib::sbrk(std::ptrdiff_t incr) {
  char* old_brk = brk_;
  if (incr <= 0 || (brk_ + incr) > max_) {
    return failed();
  }
  brk_ += incr;
  return old_brk;
}
