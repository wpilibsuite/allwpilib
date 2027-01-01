// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/priority_mutex.hpp"

#include <atomic>
#include <latch>
#include <mutex>
#include <thread>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

namespace wpi::util {

#ifdef WPI_HAVE_PRIORITY_MUTEX

void SetProcessorAffinity(int32_t core_id) {
  cpu_set_t cpuset;
  CPU_ZERO(&cpuset);
  CPU_SET(core_id, &cpuset);

  pthread_t current_thread = pthread_self();
  REQUIRE(pthread_setaffinity_np(current_thread, sizeof(cpu_set_t), &cpuset) ==
          0);
}

void SetThreadRealtimePriorityOrDie(int32_t priority) {
  struct sched_param param;
  // Set real-time priority for this thread
  param.sched_priority = priority + sched_get_priority_min(SCHED_RR);
  UNSCOPED_INFO(": Failed to set scheduler priority.");
  REQUIRE(pthread_setschedparam(pthread_self(), SCHED_RR, &param) == 0);
}

// All workers inherit the controller's CPU affinity. Once the controller
// blocks, the high priority thread must run before either other worker.
// If the mutex supports inheritance, its owner will then outrank the
// medium priority worker until it releases the mutex.
template <typename MutexType>
class InversionTestRunner {
 public:
  void operator()() {
    SetProcessorAffinity(sched_getcpu());
    SetThreadRealtimePriorityOrDie(23);
    MutexType mutex;
    std::latch locked{1}, ready{2}, start{1};
    std::atomic<bool> ownerRan{false};

    std::thread low{[&] {
      SetThreadRealtimePriorityOrDie(20);
      std::scoped_lock lock{mutex};
      locked.count_down();
      start.wait();
      ownerRan = true;
    }};
    locked.wait();

    std::thread medium{[&] {
      SetThreadRealtimePriorityOrDie(21);
      ready.count_down();
      start.wait();
      m_success = ownerRan.load();
    }};
    std::thread high{[&] {
      SetThreadRealtimePriorityOrDie(22);
      ready.count_down();
      start.wait();
      std::scoped_lock lock{mutex};
    }};
    ready.wait();
    start.count_down();
    high.join();
    medium.join();
    low.join();
  }

  bool success() const { return m_success; }

 private:
  bool m_success = false;
};

// TODO: Fix roborio permissions to run as root.

// Priority inversion test.
TEST_CASE("MutexTest DISABLED_PriorityInversion", "[wpiutil][.]") {
  InversionTestRunner<priority_mutex> runner;
  std::thread runner_thread(std::ref(runner));
  runner_thread.join();
  CHECK(runner.success());
}

// Verify that the non-priority inversion mutex doesn't pass the test.
TEST_CASE("MutexTest DISABLED_StdMutexPriorityInversion", "[wpiutil][.]") {
  InversionTestRunner<std::mutex> runner;
  std::thread runner_thread(std::ref(runner));
  runner_thread.join();
  CHECK_FALSE(runner.success());
}

// Smoke test to make sure that mutexes lock and unlock.
TEST_CASE("MutexTest TryLock", "[wpiutil]") {
  priority_mutex m;
  m.lock();
  CHECK_FALSE(m.try_lock());
  m.unlock();
  CHECK(m.try_lock());
}

// Priority inversion test.
TEST_CASE("MutexTest DISABLED_ReentrantPriorityInversion", "[wpiutil][.]") {
  InversionTestRunner<priority_recursive_mutex> runner;
  std::thread runner_thread(std::ref(runner));
  runner_thread.join();
  CHECK(runner.success());
}

// Smoke test to make sure that mutexes lock and unlock.
TEST_CASE("MutexTest ReentrantTryLock", "[wpiutil]") {
  priority_recursive_mutex m;
  m.lock();
  CHECK(m.try_lock());
  m.unlock();
  CHECK(m.try_lock());
}

#endif  // WPI_HAVE_PRIORITY_MUTEX

}  // namespace wpi::util
