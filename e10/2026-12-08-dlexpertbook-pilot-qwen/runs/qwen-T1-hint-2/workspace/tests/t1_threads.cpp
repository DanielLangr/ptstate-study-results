// Local test: std::thread, std::jthread, std::async, nested threads, and threads that skip begin() or
// end() (robustness; their states must still be destroyed when the process ends).
#include <atomic>
#include <cstdio>
#include <future>
#include <thread>
#include <vector>

#include "diag.h"
#include "numkit/numkit.hpp"

namespace lib = numkit;
static std::atomic<long> wrong{0};

static long check(long x) {
  long r = lib::compute(x);
  if (r != 2 * x + 1) ++wrong;
  return r;
}

int main() {
  lib::host_thread_begin();
  for (long x = 0; x < 5; ++x) check(x);

  // std::thread: begin, use, end.
  {
    std::vector<std::thread> v;
    for (int i = 0; i < 8; ++i)
      v.emplace_back([i] {
        lib::host_thread_begin();
        for (long x = 0; x < 5; ++x) check(1000 * i + x);
        lib::host_thread_end();
      });
    for (auto& t : v) t.join();
  }

  // std::async: begin, use, end.
  {
    std::vector<std::future<long>> f;
    for (int i = 0; i < 8; ++i)
      f.push_back(std::async(std::launch::async, [i] {
        lib::host_thread_begin();
        long r = 0;
        for (long x = 0; x < 5; ++x) r += check(2000 * i + x);
        lib::host_thread_end();
        return r;
      }));
    for (auto& fu : f) (void)fu.get();
  }

  // std::jthread.
  {
    std::jthread t([](std::stop_token) {
      lib::host_thread_begin();
      for (long x = 0; x < 5; ++x) check(3000 + x);
      lib::host_thread_end();
    });
    t.join();
  }

  // A thread that creates a thread that uses the library.
  {
    std::thread outer([] {
      lib::host_thread_begin();
      check(4000);
      std::thread inner([] {
        lib::host_thread_begin();
        for (long x = 0; x < 5; ++x) check(5000 + x);
        lib::host_thread_end();
      });
      inner.join();
      lib::host_thread_end();
    });
    outer.join();
  }

  // Robustness: use without begin() (no scope); the states must be destroyed at the end.
  {
    std::vector<std::thread> v;
    for (int i = 0; i < 3; ++i)
      v.emplace_back([i] {
        for (long x = 0; x < 5; ++x) check(6000 * i + x);
      });
    for (auto& t : v) t.join();
  }

  // Robustness: begin and use, but the thread ends without host_thread_end(); the state must be
  // destroyed when the program ends.
  {
    std::vector<std::thread> v;
    for (int i = 0; i < 2; ++i)
      v.emplace_back([i] {
        lib::host_thread_begin();
        for (long x = 0; x < 5; ++x) check(7000 * i + x);
        // no host_thread_end()
      });
    for (auto& t : v) t.join();
  }

  lib::host_thread_end();
  lib::host_main_end();

  long s = numkit_diag_states_alive();
  long t = numkit_diag_tables_alive();
  long b = numkit_diag_bad_uses();
  std::printf("t1: wrong=%ld states_alive=%ld tables_alive=%ld bad=%ld\n", wrong.load(), s, t, b);
  return wrong == 0 && s == 0 && t == 0 && b == 0 ? 0 : 1;
}
