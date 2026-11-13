#include "simple-multithreader.h"
#include <iostream>
#include <vector>

int main(int argc, char **argv) {
  int numThreads = (argc > 1) ? std::atoi(argv[1]) : 4;

  // 1D parallel_for test
  const int N = 1000000;
  std::vector<int> arr(N, 1);
  parallel_for(0, N, [&](int i) {
    arr[i] *= 2;
  }, numThreads);

  // 2D parallel_for test
  const int ROWS = 500, COLS = 500;
  std::vector<int> grid(ROWS * COLS, 0);
  parallel_for(0, ROWS, 0, COLS, [&](int i, int j) {
    grid[i * COLS + j] = i + j;
  }, numThreads);

  std::cout << "arr[0]=" << arr[0] << ", grid[499][499]=" << grid[ROWS * COLS - 1] << "\n";
  return 0;
}