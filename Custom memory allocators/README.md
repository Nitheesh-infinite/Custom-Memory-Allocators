# Custom Memory Allocators

This is a C++17 systems project that implements several custom memory
allocation strategies on top of a simulated heap. A trace-driven driver replays
allocation/free workloads and reports space utilization, throughput, and a
combined performance index.

The project is educational rather than production-grade. It is useful for
understanding allocator internals, free lists, alignment, metadata overhead,
cache-line behavior, and trace-based benchmarking.

## What This Project Shows

- How a heap can be modeled with an `sbrk`-style interface.
- How fixed-size free lists recycle blocks in O(1) time.
- How cache-line alignment improves locality but can waste memory.
- How object headers affect space utilization.
- How specialized size classes remove metadata overhead.
- How a benchmark driver compares allocators using traces.

## Build and Run

Use WSL/Linux for the intended build flow:

```sh
make clean mdriver
./mdriver -B -W -P -F -S -l
```

Run one trace:

```sh
./mdriver -f traces/trace_smart -B -W -P -F -S -l
```

Run all traces in a directory:

```sh
./mdriver -t rec_traces -B -W -P -F -S -l
```

Rebuild the simple allocator with a different fixed block size:

```sh
make clean mdriver PARAMS="-DBLOCK_SIZE=4096"
./mdriver -B -f rec_traces/trace_c1_v0
```

## Correctness Status

I checked the project with WSL using:

```sh
make clean mdriver
./mdriver -B -W -P -F -S -l
./mdriver -B -W -P -F -S -l -t rec_traces
```

The WSL build completes cleanly with `g++ -O2 -Wall -Wextra -std=c++17`.

On the default `traces/` workloads, all allocators pass the driver's validation
checks. On `rec_traces/`, some allocators correctly fail because those traces
contain requests larger than the allocator supports:

- `fixed_aligned` only supports requests up to 64 bytes.
- `smart` only supports requests up to 64 bytes.
- `simple` supports requests up to `BLOCK_SIZE`, which defaults to 1024 bytes.

The driver now treats correctness as mandatory: any failed allocation, bad
alignment, out-of-heap pointer, overlapping live block, duplicate live id,
invalid free, or payload corruption marks the run as `(failed)` and gives it an
index of `0.000`.

## Performance Metrics

The driver prints three main values.

The benchmark includes validation work: allocated payloads are filled with a
deterministic byte pattern, checked before `free`, and checked again at the end
of the trace. The driver also checks alignment, heap bounds, and overlap between
live allocations. Because of that, `Kops/sec` is best read as validated driver
throughput, not raw allocator-only speed.

`util%` measures peak requested bytes divided by peak heap size, with a 40 KB
floor to avoid unstable tiny ratios:

```txt
U = max(peak requested bytes, 40 KB) / max(peak heap bytes, 40 KB)
```

`Kops/sec` is throughput in thousands of operations per second.

`index` combines utilization and throughput:

```txt
P = 0.5 * U + 0.5 * min(1, allocator throughput / libc throughput)
```

Higher is better, but correctness comes first.

## Project Structure

```txt
allocator.hpp                 Allocator interface and alignment helpers
memlib.hpp / memlib.cpp       Simulated heap using an sbrk-like API
simple_allocator.*            Fixed-size block allocator
wrapped_allocator.*           Cache-line alignment wrapper
packed_allocator.*            Tight packing allocator with headers
fixed_aligned_allocator.*     Single 64-byte cache-line allocator
smart_allocator.*             32/64-byte two-class allocator
mdriver.cpp                   Trace parser, runner, and benchmark reporter
Makefile                      Linux/WSL build file
traces/                       Main benchmark traces
rec_traces/                   Additional recommendation/checkoff traces
WRITEUP.md                    Longer design write-up
```

## Core Components

### `MemLib`

`MemLib` is the fake memory system used by every allocator. Instead of calling
real `malloc`, allocators call:

- `sbrk(incr)` to grow the heap.
- `heap_lo()` to get the first heap address.
- `heap_hi()` to get the current last heap byte.
- `heapsize()` to measure how much simulated heap has been consumed.
- `reset()` before each trace run.

Internally it reserves a 256 MiB buffer and moves a break pointer forward.
The heap never shrinks, so allocators must reuse freed memory themselves if
they want good utilization.

### `Allocator`

`Allocator` is the common base class. Every allocator implements:

- `init()` to reset allocator state before a trace.
- `allocate(size)` to return a block or `nullptr`.
- `deallocate(ptr)` to free a block.
- `name()` for driver output.

The shared `align` namespace provides 8-byte and 64-byte alignment helpers.

## Allocators Explained

### 1. Simple Allocator

Files: `simple_allocator.hpp`, `simple_allocator.cpp`

Flag: `-B`

This allocator uses one fixed block size, controlled by `BLOCK_SIZE` and
defaulting to 1024 bytes. Every allocation request must fit inside that block.

How allocation works:

1. If `size > BLOCK_SIZE`, return `nullptr`.
2. If the free list has a block, pop and return it.
3. Otherwise grow the heap by one block using `MemLib::sbrk`.

How free works:

1. Cast the freed block to a free-list node.
2. Store the old list head inside the freed block.
3. Make this block the new free-list head.

Strengths:

- Very fast O(1) allocation and free.
- Excellent utilization when every request is exactly `BLOCK_SIZE`.
- Simple and easy to reason about.

Weaknesses:

- Wastes memory for requests much smaller than `BLOCK_SIZE`.
- Fails requests larger than `BLOCK_SIZE`.
- Only good for workloads with predictable object sizes.

### 2. Wrapped Allocator

Files: `wrapped_allocator.hpp`, `wrapped_allocator.cpp`

Flag: `-W`

This allocator wraps an underlying bump allocator and forces every returned
pointer to start on a 64-byte cache-line boundary.

How allocation works:

1. Allocate extra memory: `size + 64`.
2. Round the returned address up to the next 64-byte boundary.
3. Store the original raw pointer immediately before the aligned pointer.
4. Return the aligned pointer.

How free works:

1. Read the saved raw pointer from the word before the returned pointer.
2. Pass it back to the underlying deallocator.

Strengths:

- Guarantees cache-line-aligned payloads.
- Demonstrates how alignment wrappers work.

Weaknesses:

- Wastes up to almost a full cache line per allocation.
- Poor utilization for small objects.
- The underlying allocator here is a simple bump allocator, so memory is not
  meaningfully reused.

### 3. Packed Allocator

Files: `packed_allocator.hpp`, `packed_allocator.cpp`

Flag: `-P`

This allocator packs objects more tightly than the wrapped allocator. It stores
an 8-byte size header immediately before each returned payload and avoids
placing small objects across cache-line boundaries when possible.

How allocation works:

1. Round the request size up to 8 bytes.
2. Reserve space for a header.
3. 8-byte align the payload.
4. If a small object would cross a cache-line boundary, move it to the next
   cache line.
5. Store the requested size in the header.
6. Return the payload.

How free works:

- Currently no-op. This allocator demonstrates packing and metadata layout,
  but does not recycle freed blocks.

Strengths:

- Much better utilization than naive cache-line alignment.
- Shows the cost and purpose of per-object headers.
- Avoids unnecessary cache-line straddling.

Weaknesses:

- Does not reuse freed memory.
- Still pays an 8-byte header per object.
- Not a complete general-purpose allocator.

### 4. Fixed-Aligned Allocator

Files: `fixed_aligned_allocator.hpp`, `fixed_aligned_allocator.cpp`

Flag: `-F`

This allocator specializes in one object size: 64 bytes. Because every object
has the same size, no size header is needed. Every block is cache-line aligned.

How allocation works:

1. During `init`, align the heap to a 64-byte boundary.
2. If `size > 64`, return `nullptr`.
3. If the free list has a block, pop and return it.
4. Otherwise grow the heap by 64 bytes.

How free works:

- Push the block onto a free list stored inside freed blocks.

Strengths:

- O(1) allocation and free.
- No per-object metadata.
- 100% utilization on pure 64-byte traces.
- Excellent demonstration of size-class specialization.

Weaknesses:

- Only supports requests up to 64 bytes.
- Wastes space for much smaller objects.
- Too specialized for general-purpose use.

### 5. Smart Allocator

Files: `smart_allocator.hpp`, `smart_allocator.cpp`

Flag: `-S`

This allocator supports two size classes:

- Small: 32 bytes.
- Large: 64 bytes.

It stores two small objects in one 64-byte cache line. To avoid per-object
headers, it stores one metadata bit per cache line in a side bitmap. The bitmap
records whether a line contains small or large objects.

How allocation works:

For requests up to 32 bytes:

1. Reuse a block from `small_free_` if possible.
2. Otherwise allocate one 64-byte line.
3. Mark that line as small in the bitmap.
4. Return the first 32-byte half.
5. Put the second 32-byte half on the small free list.

For requests from 33 to 64 bytes:

1. Reuse a block from `large_free_` if possible.
2. Otherwise allocate one 64-byte line.
3. Mark that line as large in the bitmap.
4. Return the full line.

For requests larger than 64 bytes:

- Return `nullptr`.

How free works:

1. Use the side bitmap to decide whether the pointer belongs to a small or
   large allocation.
2. Mask the pointer down to the correct block base.
3. Push it onto the matching free list.

Strengths:

- O(1) allocation and free.
- No per-object header.
- 100% utilization on mixed 32/64-byte traces.
- Strong systems concept: side metadata instead of inline metadata.

Weaknesses:

- Only supports requests up to 64 bytes.
- Does not coalesce two freed 32-byte halves back into a reusable 64-byte line.
- Specialized for a very narrow workload.

## Driver Flags

```txt
-f <file>   Run one trace file
-t <dir>    Run every trace file in a directory
-B          Run simple allocator
-W          Run wrapped allocator
-P          Run packed allocator
-F          Run fixed-aligned allocator
-S          Run smart allocator
-l          Also measure libc malloc
-v          Verbose mode
-V          Extra verbose mode
-g          Accepted for autograder compatibility
-h          Print help
```

If no allocator flag is given, the driver uses the simple allocator.

## Trace Format

Each trace is a plain text file:

```txt
a <id> <size>   allocate <size> bytes and store the pointer under <id>
f <id>          free the pointer stored under <id>
```

Blank lines and lines beginning with `#` are ignored.

Example:

```txt
a 0 32
a 1 64
f 0
f 1
```

## Sample WSL Results

From `./mdriver -B -W -P -F -S -l`, all default traces pass validation:

```txt
trace_c0_nofree: smart 70.4%, packed 66.0%, wrapped 34.1%
trace_fixed64:   fixed_aligned 100.0%, smart 100.0%
trace_smart:     fixed_aligned 100.0%, smart 100.0%
```

From `./mdriver -B -W -P -F -S -l -t rec_traces`, some rows are marked
`(failed)` because the allocator does not support that request size. This is
expected for specialized allocators, and those rows receive an index of `0.000`.

## Is This Good For a Resume?

Yes, this is a good resume project if you present it honestly as a systems
programming project and polish a few things first.

Why it is resume-worthy:

- It is written in C++ and touches low-level memory concepts.
- It has multiple allocator designs, not just one toy implementation.
- It includes a benchmark driver and traces.
- It demonstrates trade-offs between throughput, utilization, metadata, and
  cache alignment.
- It gives you strong interview talking points around memory layout, free
  lists, fragmentation, and specialization.

What to improve before putting it on GitHub/resume:

- Add a short result table with exact commands and machine/compiler details.
- Remove generated files from the repository (`*.o`, `mdriver`, `mdriver.exe`).
- Consider adding unit tests for each allocator.
- Clearly state that several allocators are specialized and are not full
  replacements for `malloc`.

Suggested resume bullet:

```txt
Built a C++ trace-driven memory allocator benchmark with five allocator
strategies, including fixed-size free lists, cache-line alignment, packed
headers, and side-bitmap size classes; evaluated throughput and heap utilization
against libc malloc on synthetic workloads.
```

Shorter version:

```txt
Implemented and benchmarked custom C++ memory allocators using free lists,
cache-line alignment, packed metadata, and side-bitmaps to analyze throughput
and space-utilization trade-offs.
```

## Final Verdict

The project is correct for its intended educational traces and builds cleanly
under WSL. It is not a production allocator and should not be described that
way. With better correctness validation, cleaned generated files, and a polished
results section, it is absolutely strong enough to include on a resume,
especially for systems, C++, OS, compiler/runtime, or performance-oriented
roles.
