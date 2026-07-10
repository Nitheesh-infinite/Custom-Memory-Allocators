# Homework 6 — Custom Memory Allocators: Write-up Answers

All numbers below come from this repo's `mdriver` (`make clean mdriver`, then
the flags noted under each section). The performance index uses
`P = w·U + (1−w)·min(1, T/T_libc)` with `w = 0.5`.

---

## Checkoff 1 — fixed-size blocks (`simple_allocator.cpp`)

`SimpleAllocator::init/allocate/deallocate` were turned into a fixed-`BLOCK_SIZE` allocator with
a singly linked free list whose `next` pointers live inside the freed blocks
(`SimpleAllocator::FreeNode`). `SimpleAllocator::init()` resets the list head to `NULL`.

```
$ ./mdriver -v -B -f rec_traces/trace_c0_v0
trace_c0_v0   simple   100.0%   ...   1.000
```

Utilization is **100% (> 99%)** because every freed 1024-byte block is reused
instead of growing the heap.

## Checkoff 2 — autotuning `BLOCK_SIZE`

`SimpleAllocator::allocate()` rejects `size > BLOCK_SIZE` and rounds everything else up to
`BLOCK_SIZE`. `BLOCK_SIZE` is a compile-time tunable:

```
$ ./mdriver -B -f rec_traces/trace_c1_v0                 # default 1024 -> errors
$ make clean mdriver PARAMS="-D BLOCK_SIZE=4096"
$ ./mdriver -B -f rec_traces/trace_c1_v0                 # now clean
```

*How did OpenTuner "know" 1024 / 4096?* It doesn't read the traces. It runs the
allocator and maximizes the objective (the performance index). For a trace whose
requests are all exactly size *S*, any `BLOCK_SIZE < S` fails (objects don't fit)
and any `BLOCK_SIZE > S` wastes space (utilization drops as `S/BLOCK_SIZE`). The
index therefore peaks exactly at `BLOCK_SIZE = S`, so the optimizer converges on
1024 and 4096 respectively. The Makefile `autotune` target wires this up to
`opentuner_run.py` when OpenTuner is installed.

---

## Write-up 1 — wrapped allocator (`wrapped_allocator.cpp`)

`WrappedAllocator::allocate()` over-allocates `size + CACHE_LINE_SIZE` from
`unaligned_allocate()`, rounds the address up to the next 64-byte boundary while
leaving a word in front, and stashes the original pointer in that word so
`WrappedAllocator::deallocate()` can recover it. It assumes nothing about
`unaligned_allocate()`'s alignment.

**Wasted memory:** for each object we pay up to `CACHE_LINE_SIZE − 1` bytes of
rounding slack plus one `sizeof(void*)` back-pointer word — on the order of a
full cache line per allocation. For small objects that is enormous overhead:

```
$ ./mdriver -v -W -f traces/trace_c0_nofree
trace_c0_nofree   wrapped   34.1%   ...        # ~66% wasted on tiny objects
```

Each object now touches a single cache line, but the padding means many more
lines are resident overall — *better per-object locality, worse total footprint*.

## Write-up 2 — packed allocator (`packed_allocator.cpp`)

`PackedAllocator::allocate()` keeps the block header (the size) in the 8 bytes immediately
**before** the returned, 8-byte-aligned payload. Objects are packed back to
back; an object that fits in one cache line but would straddle two is bumped to
the next line boundary, so it still spans the minimum number of lines without
paying full 64-byte alignment.

**Wasted memory:** only the 8-byte header per object plus occasional
straddle-avoidance padding — far less than wrapped:

```
$ ./mdriver -v -P -f traces/trace_c0_nofree
trace_c0_nofree   packed   66.0%   ...         # vs wrapped's 34.1%
```

## Write-up 3 — do we still need the header? (`free(p, size)`)

**No.** The only reason `packed_allocator.cpp` stores a header is so `free()`/
`realloc()` can learn the block's size from the pointer alone. If the interface
were `free(p, size)`, the caller supplies the size, so the size header becomes
pure overhead and can be dropped entirely — recovering those 8 bytes per object
and improving utilization. (This is the C++ "sized delete" optimization.)

## Write-up 4 — fixed aligned allocator (`fixed_aligned_allocator.cpp`)

With a **single** object size (64 bytes) we need **no size header at all** —
every block is the same size, so `free()` always knows it. `FixedAlignedAllocator::init()`
aligns the heap top to 64 bytes once; thereafter every 64-byte block stays
cache-line aligned. Freed blocks go on a free list (`FixedAlignedAllocator::FreeNode`) threaded
through the blocks themselves.

```
$ ./mdriver -v -F -f traces/trace_fixed64
trace_fixed64   fixed_aligned   100.0%   ...   1.000
```

100% utilization (no header, perfect reuse) and one cache line per object.

## Write-up 5 — where to store the size? (`SMART_PTR` / `IS_SMALL`)

To support two cache-aligned classes (small 32 B, large 64 B) with **zero
per-object overhead**, we store the size class *outside the objects*: one bit per
64-byte cache line in a side bitmap (`line_is_small_` in `smart_allocator.cpp`).
That is ~0.2% metadata, none of it inside any allocation.

In C++ the handout's `IS_SMALL()` / `SMART_PTR()` macros become member
functions on `SmartAllocator` (they need the instance's bitmap, so a free
macro can't express them cleanly):

```cpp
bool  SmartAllocator::is_small(const void* p) const;   // reads line_is_small_
void* SmartAllocator::smart_ptr(const void* p) const {
  std::size_t a = is_small(p) ? small_size : large_size;  // 32 or 64
  return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(p) &
                                 ~(static_cast<std::uintptr_t>(a) - 1));
}
```

`smart_ptr()` masks the pointer down to the base of its slot (32-aligned for a
small, 64-aligned for a large); `SmartAllocator::deallocate()` uses `is_small()`
to pick the correct free list. Why a side bitmap and not a pure address bit?
See Write-ups 7–8.

## Write-up 6 — using the "wasted space" (`smart_allocator.cpp`)

A 64-byte cache line holds **two** 32-byte smalls: one at offset 0 (starts on
the line boundary) and one at offset 32 (ends on the line boundary). Both keep
at least one endpoint on a cache-line boundary, so neither wastes space.
`SmartAllocator::allocate()` carves a fresh line for a small request, returns the first
half, and pushes the second half onto the small free list — that *is* the reuse
of what would otherwise be wasted. `SmartAllocator::alloc_aligned()` provides the 64-aligned
lines; large requests take a whole line.

```
$ ./mdriver -v -S -f traces/trace_smart      # mixed 32B/64B
trace_smart   smart   100.0%   ...   1.000
```

100% utilization for a mix of both sizes — no internal fragmentation, no header.

## Write-up 7 — running out of one size class *(discussion)*

*Allocating a 32-byte object when only size-64 free entries remain:* split a free
64 into two 32s, use one, free the other. If this keeps happening with no reverse
path (small adjacent pairs are never coalesced back into a 64), you slowly grind
all large blocks into smalls. Eventually a **64-byte request fails even though
total free space is sufficient** — classic external fragmentation: the free
memory exists only as scattered 32s. The fix is the missing reverse operation:
coalescing.

## Write-up 8 — coalescing non-adjacent 32s into a 64 *(discussion)*

A 64-byte object must occupy one **contiguous, 64-aligned** cache line. Two free
32-byte blocks can merge into a 64 **only if they are the two halves of the same
aligned line** (offsets 0 and 32 of one line) — i.e. physically adjacent. Two
32s that are *not* adjacent cannot be merged in place; memory can't be teleported.

To make it possible you would need to *move* a live object so the holes line up —
i.e. a **compacting/relocating allocator**. That requires a level of indirection
(handles, or `SMART_PTR()`-style indirection) so every live pointer can be
updated when its object moves, plus a way to know which slots are free. Implement
it by tracking each aligned line's two half-slots; when both halves of a line are
free, return the line to the large free list (cheap, in-place). For non-adjacent
holes, relocate one small into the free half of a partially used line, then the
emptied line coalesces — only safe because clients reach objects through the
indirection macro.

---

## Summary table (`./mdriver -v -B -W -P -F -S -l`)

| trace            | best allocator        | util |
|------------------|-----------------------|------|
| trace_c0_v0 1024 | simple (fixed block)  | 100% |
| trace_fixed64    | fixed_aligned / smart | 100% |
| trace_smart 32/64| smart                 | 100% |
| trace_c0_nofree  | smart > packed > wrap | 70%  |

The progression — simple → wrapped → packed → fixed_aligned → smart — trades a
little generality for steadily better space utilization while keeping objects
cache-friendly.
