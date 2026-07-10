// allocator.hpp
//
// Abstract base class for every custom allocator, plus the alignment
// helpers shared across the project. (Custom Memory Allocators, C++ port.)
#pragma once

#include <cstddef>
#include <cstdint>

class MemLib;

namespace align {

constexpr std::size_t kAlignment = 8;   // malloc() 8-byte alignment
constexpr std::size_t kCacheLine = 64;  // one cache line

// Round n up to the nearest multiple of a (a must be a power of two).
constexpr std::size_t up(std::size_t n, std::size_t a) {
  return (n + (a - 1)) & ~(a - 1);
}

// Round a pointer value up to the nearest multiple of a.
inline std::uintptr_t ptr_up(std::uintptr_t p, std::size_t a) {
  return (p + (a - 1)) & ~(static_cast<std::uintptr_t>(a) - 1);
}

}  // namespace align

// Common interface implemented by every allocation strategy.
class Allocator {
 public:
  explicit Allocator(MemLib& mem) : mem_(mem) {}
  virtual ~Allocator() = default;

  Allocator(const Allocator&) = delete;
  Allocator& operator=(const Allocator&) = delete;

  // Prepare for a fresh run. Returns true on success.
  virtual bool init() = 0;

  // malloc(): return a block of at least `size` bytes, or nullptr.
  virtual void* allocate(std::size_t size) = 0;

  // free(): release a block previously returned by allocate(); nullptr ok.
  virtual void deallocate(void* ptr) = 0;

  virtual const char* name() const = 0;

 protected:
  MemLib& mem_;
};
