// smart_allocator.cpp
#include "smart_allocator.hpp"

#include <algorithm>

#include "memlib.hpp"

namespace {
// 256 MiB / 64 = 4 Mi lines -> a 512 KiB bitmap. This is allocator
// metadata, not part of the simulated heap, so it does not count against
// space utilization.
constexpr std::size_t kMaxLines = static_cast<std::size_t>(1) << 22;
}  // namespace

std::size_t SmartAllocator::line_index(const void* p) const {
  return (reinterpret_cast<std::uintptr_t>(p) - heap_base_) / align::kCacheLine;
}

void SmartAllocator::mark_line(const void* p, bool small) {
  std::size_t i = line_index(p);
  if (i >= kMaxLines) return;
  std::uint8_t bit = static_cast<std::uint8_t>(1u << (i & 7));
  if (small) {
    line_is_small_[i >> 3] |= bit;
  } else {
    line_is_small_[i >> 3] &= static_cast<std::uint8_t>(~bit);
  }
}

bool SmartAllocator::is_small(const void* p) const {
  if (p == nullptr) return false;
  std::size_t i = line_index(p);
  if (i >= kMaxLines) return false;
  return (line_is_small_[i >> 3] >> (i & 7)) & 1u;
}

void* SmartAllocator::smart_ptr(const void* p) const {
  std::size_t a = is_small(p) ? small_size : large_size;
  return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(p) &
                                 ~(static_cast<std::uintptr_t>(a) - 1));
}

void* SmartAllocator::alloc_aligned() {
  if (line_free_ != nullptr) {
    Node* node = line_free_;
    line_free_ = node->next;
    return node;
  }
  // Heap top is kept 64-aligned by init() + 64-byte grows.
  void* p = mem_.sbrk(static_cast<std::ptrdiff_t>(large_size));
  return (p == MemLib::failed()) ? nullptr : p;
}

bool SmartAllocator::init() {
  small_free_ = large_free_ = line_free_ = nullptr;
  if (line_is_small_.empty()) {
    line_is_small_.assign(kMaxLines / 8, 0);
  } else {
    std::fill(line_is_small_.begin(), line_is_small_.end(), 0);
  }

  std::uintptr_t heap_lo = reinterpret_cast<std::uintptr_t>(mem_.heap_lo());
  std::uintptr_t aligned = align::ptr_up(heap_lo, align::kCacheLine);
  if (aligned != heap_lo) {
    if (mem_.sbrk(static_cast<std::ptrdiff_t>(aligned - heap_lo)) ==
        MemLib::failed()) {
      return false;
    }
  }
  heap_base_ = aligned;
  return true;
}

void* SmartAllocator::allocate(std::size_t size) {
  if (size == 0 || size > large_size) {
    return nullptr;
  }

  if (size <= small_size) {
    // small (32-byte) request
    if (small_free_ != nullptr) {
      Node* node = small_free_;
      small_free_ = node->next;
      return node;
    }
    // Carve a fresh line into two 32-byte halves: return the first, keep
    // the second (Write-up 6: the "wasted" half is reused, not lost).
    void* line = alloc_aligned();
    if (line == nullptr) {
      return nullptr;
    }
    mark_line(line, /*small=*/true);
    auto* second = reinterpret_cast<Node*>(
        reinterpret_cast<std::uintptr_t>(line) + small_size);
    second->next = small_free_;
    small_free_ = second;
    return line;
  }

  // large (64-byte) request
  if (large_free_ != nullptr) {
    Node* node = large_free_;
    large_free_ = node->next;
    return node;
  }
  void* line = alloc_aligned();
  if (line == nullptr) {
    return nullptr;
  }
  mark_line(line, /*small=*/false);
  return line;
}

void SmartAllocator::deallocate(void* ptr) {
  if (ptr == nullptr) {
    return;
  }
  void* base = smart_ptr(ptr);
  auto* node = static_cast<Node*>(base);
  if (is_small(ptr)) {
    node->next = small_free_;
    small_free_ = node;
  } else {
    node->next = large_free_;
    large_free_ = node;
  }
}
