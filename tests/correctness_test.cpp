/*
 * Extra correctness tests for SimpleMultithreader.
 * These are OUR OWN tests and are not part of the graded sample programs.
 *
 * Build (from the project root):
 *   g++ -O2 -std=c++11 -Wall -Wextra -o correctness_test \
 *       tests/correctness_test.cpp -lpthread
 * Run:
 *   ./correctness_test | grep -v "^parallel_for"
 *
 * What is verified
 *   1. 1D: every index in [low, high) runs exactly once (including empty
 *      ranges, ranges smaller than numThreads, non-zero/negative low).
 *   2. 2D: every (i, j) runs exactly once for many shapes and bounds.
 *   3. Exactly numThreads distinct threads execute the loop body, and the
 *      calling thread is one of them (requirement 2b).
 *   4. No thread outlives a parallel_for call, i.e. no thread pool
 *      (requirement 2c). Linux only (/proc/self/task).
 *   5. A reduction (sum of indices) gives the arithmetic-series result.
 *
 * NOTE: the header renames main() to user_main() (as in the provided
 * skeleton), so a plain 'int main' is used below, like the sample programs.
 */
#include "../simple-multithreader.h"
#include <set>
#include <vector>
#include <dirent.h>

static int failures = 0;
#define CHECK(cond, msg)                                                       \
  do {                                                                         \
    if (!(cond)) {                                                             \
      printf("FAIL: %s\n", msg);                                               \
      failures++;                                                              \
    }                                                                          \
  } while (0)

static const int THREAD_COUNTS[] = {1, 2, 3, 4, 7, 16};
static const int NUM_THREAD_COUNTS = 6;

/* Number of live threads in this process (Linux only; -1 if unavailable). */
static int live_threads() {
#ifdef __linux__
  DIR *d = opendir("/proc/self/task");
  if (!d)
    return -1;
  int n = 0;
  while (struct dirent *e = readdir(d))
    if (e->d_name[0] != '.')
      n++;
  closedir(d);
  return n;
#else
  return -1;
#endif
}

/* 1. 1D exactly-once coverage. */
static void test_1d_coverage() {
  const int sizes[] = {0, 1, 7, 1000, 100003};
  const int lows[] = {0, 10, -50};
  for (int low : lows)
    for (int size : sizes)
      for (int ti = 0; ti < NUM_THREAD_COUNTS; ti++) {
        int nt = THREAD_COUNTS[ti];
        std::vector<int> hits(size > 0 ? size : 1, 0);
        parallel_for(low, low + size,
                     [&](int i) { __sync_fetch_and_add(&hits[i - low], 1); },
                     nt);
        bool ok = true;
        for (int k = 0; k < size; k++)
          if (hits[k] != 1)
            ok = false;
        CHECK(ok, "1D coverage: index not executed exactly once");
      }
}

/* 2. 2D exactly-once coverage. */
static void test_2d_coverage() {
  const int shapes[][2] = {{1, 1},  {1, 10}, {10, 1}, {37, 53},
                           {0, 5},  {5, 0},  {3, 100}};
  const int lows[][2] = {{0, 0}, {3, 4}, {-5, -7}};
  for (auto &s : shapes)
    for (auto &lw : lows)
      for (int ti = 0; ti < NUM_THREAD_COUNTS; ti++) {
        int nt = THREAD_COUNTS[ti];
        int R = s[0], C = s[1];
        std::vector<int> hits(R * C > 0 ? R * C : 1, 0);
        parallel_for(lw[0], lw[0] + R, lw[1], lw[1] + C,
                     [&](int i, int j) {
                       __sync_fetch_and_add(&hits[(i - lw[0]) * C + (j - lw[1])],
                                            1);
                     },
                     nt);
        bool ok = true;
        for (int k = 0; k < R * C; k++)
          if (hits[k] != 1)
            ok = false;
        CHECK(ok, "2D coverage: cell not executed exactly once");
      }
}

/* 3. Exactly numThreads distinct threads, including the caller. */
static void test_exact_thread_count() {
  const int counts[] = {1, 2, 4, 8};
  for (int nt : counts) {
    pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    std::set<pthread_t> ids1d, ids2d;
    parallel_for(0, 1000, [&](int) {
      pthread_mutex_lock(&mu);
      ids1d.insert(pthread_self());
      pthread_mutex_unlock(&mu);
    }, nt);
    parallel_for(0, 40, 0, 40, [&](int, int) {
      pthread_mutex_lock(&mu);
      ids2d.insert(pthread_self());
      pthread_mutex_unlock(&mu);
    }, nt);
    CHECK((int)ids1d.size() == nt, "1D: wrong number of distinct threads");
    CHECK((int)ids2d.size() == nt, "2D: wrong number of distinct threads");
    CHECK(ids1d.count(pthread_self()) == 1, "1D: caller did not do any work");
    CHECK(ids2d.count(pthread_self()) == 1, "2D: caller did not do any work");
  }
}

/* 4. No thread survives the end of a parallel_for call (no thread pool). */
static void test_no_leaked_threads() {
  int before = live_threads();
  if (before < 0) {
    printf("SKIP: live-thread check needs Linux /proc\n");
    return;
  }
  for (int nt : {2, 4, 8}) {
    parallel_for(0, 1000, [&](int) {}, nt);
    parallel_for(0, 30, 0, 30, [&](int, int) {}, nt);
    CHECK(live_threads() == before, "threads still alive after parallel_for");
  }
}

/* 5. Reduction sanity check. */
static void test_reduction() {
  const int n = 1000000;
  for (int ti = 0; ti < NUM_THREAD_COUNTS; ti++) {
    long long sum = 0;
    parallel_for(0, n, [&](int i) { __sync_fetch_and_add(&sum, (long long)i); },
                 THREAD_COUNTS[ti]);
    CHECK(sum == (long long)n * (n - 1) / 2, "reduction result is wrong");
  }
}

int main(int, char **) {
  test_1d_coverage();
  test_2d_coverage();
  test_exact_thread_count();
  test_no_leaked_threads();
  test_reduction();
  if (failures == 0)
    printf("ALL TESTS PASSED\n");
  else
    printf("%d TEST(S) FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
