// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <cstdlib>
#include <latch>
#include <thread>
#include <vector>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/util/Synchronization.hpp"

namespace {
constexpr int NUM_THREADS = 64;
std::vector<std::thread> threads;
std::latch started{NUM_THREADS};
}  // namespace

TEST_CASE("SynchronizationShutdownTest WaitingThreads", "[wpiutil]") {
  auto event = wpi::util::MakeEvent();
  REQUIRE(event != 0);
  for (int i = 0; i < NUM_THREADS; ++i) {
    threads.emplace_back([=] {
      started.count_down();
      // Shutdown must wake these waits without destroying the state they
      // access when unregistering their condition variables.
      if (wpi::util::WaitForObject(event)) {
        std::abort();
      }
    });
  }
  started.wait();
}

int main(int argc, char** argv) {
  // This executable links Synchronization.cpp directly so its singleton is
  // destroyed during CRT cleanup, including when wpiutil is a shared library.
  // Register first so joining happens after the singleton is destroyed.
  std::atexit([] {
    for (auto& thread : threads) {
      thread.join();
    }
  });
  return Catch::Session().run(argc, argv);
}
