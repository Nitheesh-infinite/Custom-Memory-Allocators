// wrapped_allocator.cpp
#include "wrapped_allocator.hpp"

#include "memlib.hpp"

void* WrappedAllocator::unaligned_allocate(std::size_t size) {
  void* p = mem_.sbrk(static_cast<std::ptrdiff_t>(align::up(size, align::kAlignment)));
  return (p == MemLib::failed()) ? nullptr : p;
}

void WrappedAllocator::unaligned_deallocate(void* /*ptr*/) {
  // Nothing to do in this model.
}

void* WrappedAllocator::allocate(std::size_t size) {
  if (size == 0) {
    return nullptr;
  }

  // Over-allocate one cache line to cover both the rounding slack and the
  // back-pointer word stored just before the aligned address.
  void* raw = unaligned_allocate(size + align::kCacheLine);
  if (raw == nullptr) {
    return nullptr;
  }

  auto raw_addr = reinterpret_cast<std::uintptr_t>(raw);
  std::uintptr_t aligned =
      align::ptr_up(raw_addr + sizeof(void*), align::kCacheLine);

  reinterpret_cast<void**>(aligned)[-1] = raw;  // remember original block
  return reinterpret_cast<void*>(aligned);
}

void WrappedAllocator::deallocate(void* ptr) {
  if (ptr == nullptr) {
    return;
  }
  unaligned_deallocate(reinterpret_cast<void**>(ptr)[-1]);
}
