# SimpleMultithreader: Using Multithreading with Ease

**CSE 231: Operating Systems, Assignment 5 (Section A)**

`simple-multithreader.h` is a header-only C++11 library that hides the
boilerplate of Pthreads behind two `parallel_for` functions. The caller passes
a C++11 lambda for the loop body, and the library splits the iterations across
a fixed number of Pthreads, waits for them, and prints the elapsed time.

## Group details

| Item | Value |
|---|---|
| Group ID | `<<FILL IN: group ID>>` |
| Member 1 | `<<FILL IN: name, roll number>>` |
| Member 2 | `<<FILL IN: name, roll number>>` |
| Private GitHub repository | `<<FILL IN: link to your PRIVATE repo>>` |

A per-member breakdown of contributions is in `DESIGN.md`.

## Contents

```
group-ID/
├── simple-multithreader.h   # the library (the actual assignment)
├── vector.cpp               # provided sample 1: 1D parallel_for (unchanged)
├── matrix.cpp               # provided sample 2: 1D + 2D parallel_for (unchanged)
├── Makefile                 # provided Makefile (unchanged)
├── README.md                # this file
├── DESIGN.md                # design document
└── tests/
    └── correctness_test.cpp # our own extra tests (not graded)
```

## Requirements

- Linux or WSL (any OS with the Unix/Pthreads APIs; not macOS, per the course
  instructions)
- `g++` with C++11 support, and GNU `make`

## Build and run

```bash
make            # builds ./vector and ./matrix  (g++ -O3 -std=c++11 ... -lpthread)

./vector [numThreads] [size]   # defaults: 2 threads, 48,000,000 elements
./matrix [numThreads] [size]   # defaults: 2 threads, 1024 x 1024
```

Examples:

```bash
./vector 1          # single-threaded baseline
./vector 2          # two threads
./matrix 1
./matrix 2
./matrix 4 2048     # 4 threads, 2048 x 2048 matrices
```

To compare the single-thread and two-thread performance, run both and compare
the `parallel_for execution time` lines.

### Expected output (matrix, 2 threads)

```
====== Welcome to Assignment-5 of the CSE231(A) ======
parallel_for execution time: ... ms (2 threads)      <- matrix initialisation (1D)
parallel_for execution time: ... ms (2 threads)      <- matrix multiply (2D)
Test Success.
parallel_for execution time: ... ms (2 threads)      <- cleanup (1D)
====== Hope you enjoyed CSE231(A) ======
```

Each `parallel_for` call prints its own time. The `Test Success` line comes
from the sample program's own verification step.

## API

```cpp
// 1D: runs lambda(i) for every i in [low, high) on numThreads threads in total
void parallel_for(int low, int high,
                  std::function<void(int)> &&lambda, int numThreads);

// 2D: runs lambda(i, j) for every i in [low1, high1), j in [low2, high2)
void parallel_for(int low1, int high1, int low2, int high2,
                  std::function<void(int, int)> &&lambda, int numThreads);
```

Usage:

```cpp
#include "simple-multithreader.h"

int main(int argc, char **argv) {          // renamed to user_main() by the header
  parallel_for(0, n, [&](int i) { C[i] = A[i] + B[i]; }, 4);
  parallel_for(0, n, 0, n, [&](int i, int j) { /* ... */ }, 4);
  return 0;
}
```

Bounds are half-open (`low` inclusive, `high` exclusive), like a normal
`for (int i = low; i < high; i++)` loop.

## How it works (short version)

1. Both versions are reduced to one shared routine, `run_parallel()`, that
   executes a linear iteration space `[0, total)`. The 2D loop is flattened in
   row-major order.
2. The space is split into `numThreads` contiguous chunks of near-equal size.
3. `numThreads - 1` Pthreads are created. The **calling (main) thread runs the
   first chunk itself**, so exactly `numThreads` threads execute the loop,
   including the main thread.
4. All Pthreads are joined before the call returns. There is no thread pool:
   every call creates its own threads and they are gone when it returns.
5. The wall-clock time of the whole call is printed.

The full explanation, the chunking formula and the design decisions are in
`DESIGN.md`.

## Error handling

The library prints a message to `stderr` and exits with a non-zero status when:

- `numThreads < 1`
- `high < low` (for either loop in the 2D version)
- `pthread_create` or `pthread_join` fails

## Testing

The provided samples are the main test:

```bash
make && ./vector 1 && ./vector 2 && ./matrix 1 && ./matrix 2
```

We also wrote an additional test program (`tests/correctness_test.cpp`) that
checks that every iteration runs exactly once (including empty ranges, ranges
smaller than the thread count and non-zero or negative lower bounds), that
exactly `numThreads` distinct threads run the body (including the caller), and
that no threads are left alive after a call:

```bash
g++ -O2 -std=c++11 -Wall -Wextra -o correctness_test tests/correctness_test.cpp -lpthread
./correctness_test | grep -v "^parallel_for"      # expect: ALL TESTS PASSED
```

The tests were also run under ThreadSanitizer
(`-fsanitize=thread`) with no data races reported.

## Constraints followed

- Pthreads only: no `std::thread`, `std::async` or other C++ parallel APIs.
- No thread pool: threads are created per call and terminate when it returns.
- Exactly `numThreads` threads of execution, including the main thread.
- The two sample programs and the Makefile are used without any change.
- Execution time is printed for every `parallel_for` call.
- Error checking at all points where input or system calls can fail.
- The header contains the provided skeleton (`user_main` / `demonstration` /
  `main` / `#define main user_main`) unchanged, with the implementation added
  above it.

## Notes

- The repository is **private**, as required. Do not publish this solution.
