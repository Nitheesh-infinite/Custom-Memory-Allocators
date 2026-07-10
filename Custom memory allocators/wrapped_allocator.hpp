// wrapped_allocator.hpp
//
// Wraps an "unaligned" allocator so every block starts on a cache-line
// boundary (Write-up 1).
#pragma once

#include "allocator.hpp"

class WrappedAllocator : public Allocator {
 public:
  explicit WrappedAllocator(MemLib& mem) : Allocator(mem) {}

  bool init() override { return true; }
  void* allocate(std::size_t size) override;
  void deallocate(void* ptr) override;
  const char* name() const override { return "wrapped"; }

 private:
  // The underlying allocator the wrapper has no alignment guarantees from.
  void* unaligned_allocate(std::size_t size);
  void unaligned_deallocate(void* ptr);
};
