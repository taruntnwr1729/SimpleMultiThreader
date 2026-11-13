#ifndef SIMPLE_MULTITHREADER_H
#define SIMPLE_MULTITHREADER_H

/*
 * SimpleMultithreader: a header-only, Pthread-based parallel_for library.
 *
 * Design summary
 * --------------
 * Both parallel_for variants (1D and 2D) are reduced to the same problem:
 * "run a linear iteration space [0, total) on numThreads threads".
 *
 *   1. The caller-specific loop (1D or 2D) is wrapped in a RangeFn, a
 *      std::function that executes the iterations in [begin, end).
 *   2. run_parallel() splits [0, total) into numThreads contiguous,
 *      near-equal chunks (the first total % numThreads chunks get one
 *      extra iteration).
 *   3. numThreads-1 Pthreads are created for chunks 1..numThreads-1, and the
 *      calling (main) thread executes chunk 0 itself, so the total number of
 *      threads of execution is exactly numThreads.
 *   4. All Pthreads are joined before returning (no thread pool), and the
 *      elapsed time of the whole call is printed.
 *
 * Only Pthreads are used for threading (no std::thread / std::async).
 */

#include <iostream>
#include <list>
#include <functional>
#include <stdlib.h>
#include <cstring>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <vector>
#include <pthread.h>

/* ------------------------------------------------------------------------- *
 *  Internal implementation details (not part of the public API)
 * ------------------------------------------------------------------------- */
namespace smt_detail {

/* Executes the iterations with linear indices in [begin, end). */
typedef std::function<void(long long, long long)> RangeFn;

/* Argument handed to every thread (one per thread, lives in run_parallel). */
struct ThreadArg {
  const RangeFn *fn;
  long long begin;
  long long end;
};

/* Pthread entry point: unpack the argument and run the assigned chunk. */
inline void *thread_entry(void *p) {
  ThreadArg *a = static_cast<ThreadArg *>(p);
  (*a->fn)(a->begin, a->end);
  return NULL;
}

/* Print an error message and terminate the program. */
inline void fatal(const char *msg, int code = 0) {
  if (code != 0)
    fprintf(stderr, "SimpleMultithreader error: %s (%s)\n", msg, strerror(code));
  else
    fprintf(stderr, "SimpleMultithreader error: %s\n", msg);
  exit(EXIT_FAILURE);
}

/*
 * Compute the half-open chunk [begin, end) of thread 't' (0-based) when
 * 'total' iterations are divided among 'n' threads as evenly as possible.
 */
inline void chunk_for(long long total, int n, int t,
                      long long &begin, long long &end) {
  long long base = total / n;
  long long rem = total % n;
  long long extra = (t < rem) ? t : rem;
  begin = (long long)t * base + extra;
  end = begin + base + ((t < rem) ? 1 : 0);
}

/*
 * Run 'fn' over the linear iteration space [0, total) using exactly
 * 'numThreads' threads (the caller + numThreads-1 Pthreads), wait for all of
 * them, and print the total execution time.
 */
inline void run_parallel(long long total, int numThreads, const RangeFn &fn) {
  if (numThreads < 1)
    fatal("numThreads must be at least 1");

  auto startTime = std::chrono::steady_clock::now();

  std::vector<ThreadArg> args(numThreads);
  std::vector<pthread_t> tids(numThreads); /* tids[0] unused: main thread */

  for (int t = 0; t < numThreads; t++) {
    args[t].fn = &fn;
    chunk_for(total, numThreads, t, args[t].begin, args[t].end);
  }

  /* Spawn numThreads-1 workers (chunks 1..numThreads-1). */
  int created = 0;
  int createErr = 0;
  for (int t = 1; t < numThreads; t++) {
    createErr = pthread_create(&tids[t], NULL, thread_entry, &args[t]);
    if (createErr != 0)
      break;
    created++;
  }

  /* The main thread executes chunk 0 (only if every spawn succeeded). */
  if (createErr == 0)
    thread_entry(&args[0]);

  /* Join every thread that was actually created. */
  for (int t = 1; t <= created; t++) {
    int rc = pthread_join(tids[t], NULL);
    if (rc != 0)
      fatal("pthread_join failed", rc);
  }
  if (createErr != 0)
    fatal("pthread_create failed", createErr);

  auto endTime = std::chrono::steady_clock::now();
  double ms =
      std::chrono::duration<double, std::milli>(endTime - startTime).count();
  std::cout << "parallel_for execution time: " << ms << " ms (" << numThreads
            << " thread" << (numThreads == 1 ? "" : "s") << ")\n";
}

} /* namespace smt_detail */

/* ------------------------------------------------------------------------- *
 *  Public API
 * ------------------------------------------------------------------------- */

/*
 * One-dimensional parallel for: executes lambda(i) for every i in
 * [low, high) using 'numThreads' threads in total.
 */
inline void parallel_for(int low, int high, std::function<void(int)> &&lambda,
                         int numThreads) {
  if (high < low)
    smt_detail::fatal("parallel_for: high must be >= low");

  long long total = (long long)high - (long long)low;

  smt_detail::run_parallel(
      total, numThreads, [&](long long b, long long e) {
        for (long long k = b; k < e; k++)
          lambda(low + (int)k);
      });
}

/*
 * Two-dimensional parallel for: executes lambda(i, j) for every
 * i in [low1, high1) and j in [low2, high2) using 'numThreads' threads in
 * total. The (i, j) space is flattened in row-major order and split evenly,
 * so the work stays balanced even when the outer loop is short.
 */
inline void parallel_for(int low1, int high1, int low2, int high2,
                         std::function<void(int, int)> &&lambda,
                         int numThreads) {
  if (high1 < low1 || high2 < low2)
    smt_detail::fatal("parallel_for: high must be >= low for both loops");

  long long cols = (long long)high2 - (long long)low2;
  long long total = ((long long)high1 - (long long)low1) * cols;

  smt_detail::run_parallel(
      total, numThreads, [&](long long b, long long e) {
        if (b >= e)
          return;
        /* Recover the starting (i, j) once, then just step through. */
        int i = low1 + (int)(b / cols);
        int j = low2 + (int)(b % cols);
        for (long long k = b; k < e; k++) {
          lambda(i, j);
          if (++j == high2) {
            j = low2;
            i++;
          }
        }
      });
}

/* ------------------------------------------------------------------------- *
 *  Provided driver: user programs define main(), which the macro at the very
 *  end of this file renames to user_main().
 * ------------------------------------------------------------------------- */
int user_main(int argc, char **argv);

/* Demonstration on how to pass lambda as parameter.
 * "&&" means r-value reference. You may read about it online.
 */
void demonstration(std::function<void()> && lambda) {
  lambda();
}

int main(int argc, char **argv) {
  /* 
   * Declaration of a sample C++ lambda function
   * that captures variable 'x' by value and 'y'
   * by reference. Global variables are by default
   * captured by reference and are not to be supplied
   * in the capture list. Only local variables must be 
   * explicity captured if they are used inside lambda.
   */
  int x=5,y=1;
  // Declaring a lambda expression that accepts void type parameter
  auto /*name*/ lambda1 = /*capture list*/[/*by value*/ x, /*by reference*/ &y](void) {
    /* Any changes to 'x' will throw compilation error as x is captured by value */
    y = 5;
    std::cout<<"====== Welcome to Assignment-"<<y<<" of the CSE231(A) ======\n";
    /* you can have any number of statements inside this lambda body */
  };
  // Executing the lambda function
  demonstration(lambda1); // the value of x is still 5, but the value of y is now 5

  int rc = user_main(argc, argv);
 
  auto /*name*/ lambda2 = [/*nothing captured*/]() {
    std::cout<<"====== Hope you enjoyed CSE231(A) ======\n";
    /* you can have any number of statements inside this lambda body */
  };
  demonstration(lambda2);
  return rc;
}

#define main user_main

#endif /* SIMPLE_MULTITHREADER_H */
