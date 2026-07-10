// packed_allocator.cpp
#include "packed_allocator.hpp"

#include "memlib.hpp"

void* PackedAllocator::allocate(std::size_t size) {
  if (size == 0) {
    return nullptr;
  }

  std::size_t need = align::up(size, align::kAlignment);

  auto lo = reinterpret_cast<std::uintptr_t>(mem_.heap_lo());
  std::uintptr_t top =
      (mem_.heapsize() == 0)
          ? lo
          : reinterpret_cast<std::uintptr_t>(mem_.heap_hi()) + 1;

  // Reserve the header word, then 8-byte align the payload.
  std::uintptr_t payload =
      align::ptr_up(top + sizeof(std::size_t), align::kAlignment);

  // If the object fits in one cache line but would straddle two here,
  // bump it to the next cache-line boundary.
  if (need <= align::kCacheLine) {
    std::uintptr_t off = payload & (align::kCacheLine - 1);
    if (off + need > align::kCacheLine) {
      payload = align::ptr_up(payload, align::kCacheLine);
    }
  }

  std::uintptr_t end = payload + need;
  auto incr = static_cast<std::ptrdiff_t>(end - top);
  if (mem_.sbrk(incr) == MemLib::failed()) {
    return nullptr;
  }

  reinterpret_cast<std::size_t*>(payload)[-1] = size;  // store header
  return reinterpret_cast<void*>(payload);
}

void PackedAllocator::deallocate(void* /*ptr*/) {
  // Single-threaded section: freed memory is not reused; the header keeps
  // the size available for realloc()/validation later.
}
