// fixed_aligned_allocator.cpp
#include "fixed_aligned_allocator.hpp"

#include "memlib.hpp"

bool FixedAlignedAllocator::init() {
  free_head_ = nullptr;

  // Align the heap top to 64 bytes once; every 64-byte block keeps it so.
  auto lo = reinterpret_cast<std::uintptr_t>(mem_.heap_lo());
  std::uintptr_t aligned = align::ptr_up(lo, fixed_size);
  if (aligned != lo) {
    if (mem_.sbrk(static_cast<std::ptrdiff_t>(aligned - lo)) ==
        MemLib::failed()) {
      return false;
    }
  }
  return true;
}

void* FixedAlignedAllocator::allocate(std::size_t size) {
  if (size > fixed_size) {
    return nullptr;  // only one size class
  }

  if (free_head_ != nullptr) {
    FreeNode* node = free_head_;
    free_head_ = node->next;
    return node;
  }

  void* p = mem_.sbrk(static_cast<std::ptrdiff_t>(fixed_size));
  if (p == MemLib::failed()) {
    return nullptr;
  }
  return p;
}

void FixedAlignedAllocator::deallocate(void* ptr) {
  if (ptr == nullptr) {
    return;
  }
  auto* node = static_cast<FreeNode*>(ptr);
  node->next = free_head_;
  free_head_ = node;
}
