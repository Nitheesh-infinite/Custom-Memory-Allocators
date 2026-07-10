// packed_allocator.hpp
//
// Packs objects tightly so each spans the minimal number of cache lines,
// keeping an 8-byte size header just before the payload (Write-up 2).
#pragma once

#include "allocator.hpp"

class PackedAllocator : public Allocator {
 public:
  explicit PackedAllocator(MemLib& mem) : Allocator(mem) {}

  bool init() override { return true; }
  void* allocate(std::size_t size) override;
  void deallocate(void* ptr) override;
  const char* name() const override { return "packed"; }
};
