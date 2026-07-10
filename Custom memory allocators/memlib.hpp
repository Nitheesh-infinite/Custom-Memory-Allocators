// memlib.hpp
//
// A model of the memory system the allocators run on top of: a single,
// contiguous, monotonically growing heap reached through sbrk().
#pragma once

#include <cstddef>
#include <cstdint>

class MemLib {
 public:
  MemLib();
  ~MemLib();

  MemLib(const MemLib&) = delete;
  MemLib& operator=(const MemLib&) = delete;

  // Reset the brk pointer, giving an empty heap again.
  void reset();

  // Extend the heap by incr (> 0) bytes; returns the start of the new
  // area, or the failure sentinel (see failed()).
  void* sbrk(std::ptrdiff_t incr);

  void* heap_lo() const { return start_; }
  void* heap_hi() const { return brk_ - 1; }
  std::size_t heapsize() const {
    return static_cast<std::size_t>(brk_ - start_);
  }
  static constexpr std::size_t pagesize() { return 4096; }

  // Sentinel returned by sbrk() on failure (mirrors Unix sbrk()).
  static void* failed() { return reinterpret_cast<void*>(-1); }

 private:
  char* start_ = nullptr;  // first byte of the heap
  char* brk_ = nullptr;    // one past the last live byte
  char* max_ = nullptr;    // one past the largest legal address
};
