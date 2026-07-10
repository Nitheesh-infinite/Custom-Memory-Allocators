// simple_allocator.cpp
#include "simple_allocator.hpp"

#include "memlib.hpp"

bool SimpleAllocator::init() {
  free_head_ = nullptr;
  return true;
}

void* SimpleAllocator::allocate(std::size_t size) {
  // Serve every size <= block_size; reject anything larger.
  if (size > block_size) {
    return nullptr;
  }
  size = block_size;

  if (free_head_ != nullptr) {  // reuse a freed block
    FreeNode* node = free_head_;
    free_head_ = node->next;
    return node;
  }

  void* p = mem_.sbrk(static_cast<std::ptrdiff_t>(align::up(block_size, align::kAlignment)));
  if (p == MemLib::failed()) {
    return nullptr;
  }
  return p;
}

void SimpleAllocator::deallocate(void* ptr) {
  if (ptr == nullptr) {
    return;
  }
  auto* node = static_cast<FreeNode*>(ptr);
  node->next = free_head_;
  free_head_ = node;
}
