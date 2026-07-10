// smart_allocator.hpp
//
// Two cache-aligned size classes (small 32 B, large 64 B) with zero
// per-object overhead (Write-ups 5 & 6).
//
// The size class is recorded outside the objects, as one bit per 64-byte
// cache line in a side bitmap. is_small()/smart_ptr() are the C++ analogues
// of the handout's IS_SMALL() / SMART_PTR() macros.
#pragma once

#include <cstdint>
#include <vector>

#include "allocator.hpp"

class SmartAllocator : public Allocator {
 public:
  explicit SmartAllocator(MemLib& mem) : Allocator(mem) {}

  bool init() override;
  void* allocate(std::size_t size) override;
  void deallocate(void* ptr) override;
  const char* name() const override { return "smart"; }

  static constexpr std::size_t small_size = 32;
  static constexpr std::size_t large_size = align::kCacheLine;  // 64

  // True iff p points at a small (32-byte) object.
  bool is_small(const void* p) const;

  // Base address of p's slot (32-aligned small, 64-aligned large).
  void* smart_ptr(const void* p) const;

 private:
  struct Node {
    Node* next;
  };

  void* alloc_aligned();  // a fresh 64-aligned cache line
  std::size_t line_index(const void* p) const;
  void mark_line(const void* p, bool small);

  Node* small_free_ = nullptr;
  Node* large_free_ = nullptr;
  Node* line_free_ = nullptr;

  std::uintptr_t heap_base_ = 0;
  std::vector<std::uint8_t> line_is_small_;  // one bit per cache line
};
