// simple_allocator.hpp
//
// Fixed-size-block allocator backed by a free list (Checkoffs 1 & 2).
#pragma once

#include "allocator.hpp"

// BLOCK_SIZE is a tunable parameter; override with -DBLOCK_SIZE=<n>.
#ifndef BLOCK_SIZE
#define BLOCK_SIZE 1024
#endif

class SimpleAllocator : public Allocator {
 public:
  explicit SimpleAllocator(MemLib& mem) : Allocator(mem) {}

  bool init() override;
  void* allocate(std::size_t size) override;
  void deallocate(void* ptr) override;
  const char* name() const override { return "simple"; }

  static constexpr std::size_t block_size = BLOCK_SIZE;

 private:
  // Freed blocks (>= block_size bytes) hold the next pointer in place.
  struct FreeNode {
    FreeNode* next;
  };
  FreeNode* free_head_ = nullptr;
};
