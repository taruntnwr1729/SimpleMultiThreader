# Design Document: SimpleMultithreader

**CSE 231: Operating Systems, Assignment 5 (Section A)**

| Item | Value |
|---|---|
| Group ID | `<<FILL IN: group ID>>` |
| Private GitHub repository | `<<FILL IN: link to your PRIVATE repo>>` |

---

## 1. Contribution of each member

> **Fill this in honestly before submitting.** The assignment requires the
> design document to state who did what. The rows below are a template.

| Member | Roll no. | Contribution |
|---|---|---|
| `<<FILL IN: Member 1>>` | `<<FILL IN>>` | `<<FILL IN: e.g. 1D parallel_for, chunking logic, error handling>>` |
| `<<FILL IN: Member 2>>` | `<<FILL IN>>` | `<<FILL IN: e.g. 2D parallel_for, timing, testing, documentation>>` |

---

## 2. Goal and constraints

Programmers who use Pthreads directly have to write a lot of boilerplate:
packing arguments into a struct, writing a C-style thread function, creating
and joining threads, and splitting the iterations by hand. `simple-multithreader.h`
moves that work into a header-only library so the programmer writes only
`parallel_for(low, high, lambda, numThreads)`.

The handout's constraints, and where each one is met:

| Requirement (handout section 2) | How it is met |
|---|---|
| (a) No thread pool; no `std::thread` / `std::async` | Only `pthread_create` / `pthread_join`; threads are created inside each call (section 4) |
| (b) Exactly `numThreads` threads, **including the main thread** | `numThreads - 1` Pthreads plus the calling thread (section 4) |
| (c) New threads per call, terminated when the call ends | Every thread is joined before `run_parallel()` returns |
| (d) Modular, no code repetition | 1D and 2D share one routine, `run_parallel()` (section 3) |
| (e) Provided samples used unchanged | `vector.cpp` and `matrix.cpp` are untouched; the header keeps the provided skeleton |
| (f) Print total execution time of each call | `run_parallel()` prints the time of every call |
| 3(b) Proper error checking | Section 6 |

---

## 3. Architecture

The key idea is that a 1D loop and a 2D loop are the same problem once the 2D
iteration space is flattened: *run a set of numbered iterations on N threads.*
So both public functions are thin adapters over one shared engine.

```
parallel_for(low, high, f, n)              parallel_for(low1,high1,low2,high2, f, n)
        │  validate, total = high-low              │  validate, total = rows*cols
        │  wrap loop in a RangeFn                  │  wrap loop in a RangeFn
        └───────────────┬──────────────────────────┘
                        ▼
         smt_detail::run_parallel(total, n, RangeFn)
              ├─ chunk_for()      split [0,total) into n chunks
              ├─ pthread_create   for chunks 1 .. n-1
              ├─ thread_entry()   main thread runs chunk 0
              ├─ pthread_join     all created threads
              └─ print elapsed time
```

Components in `simple-multithreader.h` (all inside `namespace smt_detail`
except the two public functions):

| Name | Role |
|---|---|
| `RangeFn` | `std::function<void(long long, long long)>`. Executes the iterations whose linear indices are in `[begin, end)`. |
| `ThreadArg` | Per-thread argument: `{ const RangeFn *fn; long long begin, end; }`. |
| `thread_entry(void*)` | The C-style function handed to `pthread_create`. Unpacks a `ThreadArg` and calls the `RangeFn`. The main thread also calls it directly for its own chunk, so the work path is identical for every thread. |
| `chunk_for()` | Computes the `[begin, end)` range of thread `t`. |
| `run_parallel()` | Creates threads, runs the main thread's chunk, joins, times and prints. |
| `fatal()` | Prints an error to `stderr` and exits. |
| `parallel_for` (1D, 2D) | Public API. Validate input, build the `RangeFn`, call `run_parallel()`. |

Why `std::function` and not a templated lambda type: `pthread_create` needs a
plain function pointer with a `void*` argument, so the lambda's concrete type
has to be erased. `RangeFn` does that once per call, at the cost of one
indirect call per thread (not per iteration, because the loop over the chunk
lives *inside* the `RangeFn`).

---

## 4. Work division and thread lifecycle

### 4.1 Static contiguous chunking

For `total` iterations and `n` threads, thread `t` (0-based) gets:

```
base  = total / n
rem   = total % n
begin = t * base + min(t, rem)
end   = begin + base + (t < rem ? 1 : 0)
```

The first `rem` threads receive one extra iteration, so chunk sizes differ by
at most 1.

Worked example, `total = 10`, `n = 3` (`base = 3`, `rem = 1`):

| Thread | Range | Size |
|---|---|---|
| 0 (main) | `[0, 4)` | 4 |
| 1 | `[4, 7)` | 3 |
| 2 | `[7, 10)` | 3 |

The chunks are contiguous, non-overlapping and cover `[0, total)` exactly once.

### 4.2 2D loops

The 2D space `[low1, high1) x [low2, high2)` has `rows * cols` cells and is
flattened in row-major order: linear index `k` is the cell
`(low1 + k / cols, low2 + k % cols)`. The same `chunk_for()` then divides the
flattened space.

Each thread computes its starting `(i, j)` **once** from `begin` (one division
and one modulo), then advances with `++j` and a wrap to the next row. There is
no division inside the inner loop.

Example, `rows = 2`, `cols = 3`, `n = 4` (`total = 6`):

| Thread | Cells |
|---|---|
| 0 (main) | (0,0), (0,1) |
| 1 | (0,2), (1,0) |
| 2 | (1,1) |
| 3 | (1,2) |

**Why flatten instead of splitting only the outer loop?** Splitting rows only
is simpler, but when the outer loop is short (for example 3 rows and 8
threads) most threads would get nothing. Flattening keeps the load balanced for
any shape, and it reuses the 1D code path entirely, which removes duplication.

### 4.3 Thread lifecycle (the "exact thread count" rule)

1. Compute all `n` chunks into a `std::vector<ThreadArg>` (one slot per
   thread; the vector is never resized after this, so the addresses passed to
   threads stay valid).
2. For `t = 1 .. n-1`, `pthread_create(&tids[t], NULL, thread_entry, &args[t])`.
3. The **calling thread runs chunk 0** by calling `thread_entry(&args[0])`.
   Total threads of execution = `(n - 1) + 1 = n`, including main.
4. `pthread_join` every created thread.
5. Print the elapsed time and return.

There is no pool: nothing persists between calls, and every thread has
terminated by the time `parallel_for` returns. The `RangeFn` and the lambda it
refers to live on the caller's stack for the duration of the call and are only
used before the joins complete, so no thread can touch a dangling reference.

`numThreads = 1` is valid: no Pthread is created and the main thread does all
the work, which gives a clean single-thread baseline for comparison.

### 4.4 Alternatives considered

| Option | Verdict |
|---|---|
| Cyclic split (thread `t` takes `t, t+n, t+2n, ...`) | Poor spatial locality and false-sharing risk on adjacent array elements (e.g. `C[i]`). Rejected. |
| Dynamic scheduling (threads grab chunks from a shared counter) | Better for uneven iteration costs, but needs synchronisation and is unnecessary for the uniform loops in the handout. Rejected for simplicity. |
| Split only the outer loop in 2D | Unbalanced for short outer loops, and a second code path. Rejected (section 4.2). |
| Contiguous static chunks (chosen) | No synchronisation, good cache locality, deterministic, simple to reason about. |

---

## 5. Timing

`run_parallel()` reads `std::chrono::steady_clock` (monotonic, so it is not
affected by system clock changes) at the start of the call and again after all
joins, then prints:

```
parallel_for execution time: <ms> ms (<n> threads)
```

The measured interval is the **whole call**: chunk setup, thread creation,
execution and joins. This matches the handout's "total execution time for each
call of a parallel_for". Thread creation costs are therefore included, which is
the honest cost of the no-thread-pool design.

---

## 6. Error handling

| Situation | Behaviour |
|---|---|
| `numThreads < 1` | Message to `stderr`, `exit(EXIT_FAILURE)` |
| `high < low` (1D) or `high1 < low1` / `high2 < low2` (2D) | Message to `stderr`, `exit(EXIT_FAILURE)` |
| `low == high` (empty range) | Valid: every thread gets an empty chunk and the call completes normally |
| `numThreads > number of iterations` | Valid: surplus threads get empty chunks |
| `pthread_create` fails | Threads already created are joined, then message (with `strerror`) and `exit(EXIT_FAILURE)`. The main thread does not run its chunk, because the loop could not be completed correctly. |
| `pthread_join` fails | Message (with `strerror`) and `exit(EXIT_FAILURE)` |

Sizes are computed in `long long`, so a large range such as `rows * cols` does
not overflow while splitting. Loop indices handed to the lambda are `int`,
matching the required API.

---

## 7. Testing

### 7.1 Provided samples
`vector.cpp` and `matrix.cpp` were built with the provided Makefile and run
with 1, 2, 3, 5 and 8 threads. Both pass their own `assert`-based result
checks. The matrix sample exercises both the 1D (initialisation, cleanup) and
2D (multiplication) APIs.

### 7.2 Extra tests (`tests/correctness_test.cpp`)
| Check | What it proves |
|---|---|
| Every index/cell executed exactly once, for sizes `{0, 1, 7, 1000, 100003}`, many 2D shapes, thread counts `{1, 2, 3, 4, 7, 16}`, and lower bounds `0`, positive and negative | Chunking has no gaps or overlaps, including edge cases |
| Set of distinct `pthread_self()` values inside the loop has size exactly `numThreads` and contains the caller | Requirement 2(b) |
| Count of `/proc/self/task` entries is the same before and after each call | Requirement 2(c): no threads outlive the call |
| Parallel sum of `0..n-1` equals `n(n-1)/2` | End-to-end result correctness |

### 7.3 Race detection
The extra tests and both samples were run under ThreadSanitizer
(`-fsanitize=thread`) and reported no data races. The library itself shares no
mutable state between threads: each thread has its own `ThreadArg`, and the
chunks do not overlap.

---

## 8. Performance

The handout asks for a measurable improvement with two threads over one.

**Expectation.** The inner loops of the matrix multiplication do a lot of
arithmetic per element, so the sample is compute-bound and should scale close to
the number of physical cores (about 2x for two threads). The vector addition is
memory-bandwidth-bound, so its speed-up is smaller and saturates once memory
bandwidth is used up.

**Measurements** (fill in with *your* results from a multi-core machine; run
each several times and use a representative value):

| Machine / CPU cores | Program | 1 thread (ms) | 2 threads (ms) | Speed-up |
|---|---|---|---|---|
| `<<FILL IN>>` | `./matrix` (multiply step, 1024) | `<<FILL IN>>` | `<<FILL IN>>` | `<<FILL IN>>` |
| `<<FILL IN>>` | `./vector` (48M elements) | `<<FILL IN>>` | `<<FILL IN>>` | `<<FILL IN>>` |

Commands: `./matrix 1`, `./matrix 2`, `./vector 1`, `./vector 2`.

---

## 9. Limitations and possible extensions

- **Static scheduling.** If iteration costs vary a lot, some threads will finish
  early. Dynamic chunk scheduling would fix this at the cost of synchronisation.
- **Fatal errors exit the process.** This keeps the API simple (no return codes
  in the required signature) but a larger library would report errors to the
  caller.
- **Exceptions thrown by a lambda** are not caught; an exception escaping a
  Pthread terminates the program. The handout's use cases do not throw.
- **Thread creation cost** is paid on every call because pooling is forbidden.
  For very small loops, a single thread can be faster than several.
- **`int` loop indices**, as required by the API signature.
