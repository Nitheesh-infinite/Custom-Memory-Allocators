// fixed_aligned_allocator.hpp
//
// One 64-byte size class, cache-aligned, no size header, free list
// (Write-up 4).
#pragma once

#include "allocator.hpp"

class FixedAlignedAllocator : public Allocator {
 public:
  explicit FixedAlignedAllocator(MemLib& mem) : Allocator(mem) {}

  bool init() override;
  void* allocate(std::size_t size) override;
  void deallocate(void* ptr) override;
  const char* name() const override { return "fixed_aligned"; }

  static constexpr std::size_t fixed_size = align::kCacheLine;  // 64

 private:
  struct FreeNode {
    FreeNode* next;
  };
  FreeNode* free_head_ = nullptr;
};
