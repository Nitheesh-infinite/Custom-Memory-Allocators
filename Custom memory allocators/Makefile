# Makefile for Custom Memory Allocators (C++)
#
#   make mdriver                       build the driver
#   make clean mdriver                 rebuild from scratch
#   make clean mdriver PARAMS="-DBLOCK_SIZE=4096"
#                                      override a tunable parameter
#   make autotune TRACE_FILE=...       run OpenTuner (if installed)

CXX      ?= g++
CXXFLAGS ?= -O2 -Wall -Wextra -std=c++17
PARAMS   ?=

OBJ = memlib.o mdriver.o \
      simple_allocator.o wrapped_allocator.o packed_allocator.o \
      fixed_aligned_allocator.o smart_allocator.o

HDR = allocator.hpp memlib.hpp simple_allocator.hpp wrapped_allocator.hpp \
      packed_allocator.hpp fixed_aligned_allocator.hpp smart_allocator.hpp

mdriver: $(OBJ)
	$(CXX) $(CXXFLAGS) $(PARAMS) -o $@ $(OBJ)

%.o: %.cpp $(HDR)
	$(CXX) $(CXXFLAGS) $(PARAMS) -c -o $@ $<

# Section 4: autotuning hook. Requires OpenTuner + opentuner_run.py.
autotune:
	@if [ -f opentuner_run.py ]; then \
	  ./opentuner_run.py --test-limit=300 --no-dups --display-frequency=20 \
	    --trace-file=$(TRACE_FILE); \
	else \
	  echo "OpenTuner not installed (opentuner_run.py missing)."; \
	fi

clean:
	rm -f $(OBJ) mdriver

.PHONY: clean autotune
