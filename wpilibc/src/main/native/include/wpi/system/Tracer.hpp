// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>
#include <string_view>

#include "wpi/hal/monotonic_clock.hpp"
#include "wpi/util/StringMap.hpp"

namespace wpi::util {
class raw_ostream;
}  // namespace wpi::util

namespace wpi {

namespace impl {
/** Stops background epoch reporting and waits for any active report. */
void ShutdownEpochReporter();
}  // namespace impl

/**
 * A class for keeping track of how much time it takes for different parts of
 * code to execute. This is done with epochs, that are added to calls to
 * AddEpoch() and can be printed with a call to PrintEpochs().
 *
 * Epochs are a way to partition the time elapsed so that when overruns occur,
 * one can determine which parts of an operation consumed the most time.
 */
class Tracer {
 public:
  /**
   * Constructs a Tracer instance.
   *
   * HAL must be initialized before construction.
   *
   * Do not construct tracers from std::atexit handlers or during static
   * destruction.
   */
  Tracer();

  /**
   * Restarts the epoch timer.
   */
  void ResetTimer();

  /**
   * Clears all epochs.
   */
  void ClearEpochs();

  /**
   * Adds time since last epoch to the list printed by PrintEpochs().
   *
   * Epochs are a way to partition the time elapsed so that when overruns occur,
   * one can determine which parts of an operation consumed the most time.
   *
   * @param epochName The name to associate with the epoch.
   */
  void AddEpoch(std::string_view epochName);

  /**
   * Queues a snapshot of the current epochs for background formatting and
   * reporting to the Driver Station. If the shared queue is full, the new
   * report is dropped.
   */
  void PrintEpochs();

  /**
   * Formats and writes the current epochs to a stream on the calling thread.
   *
   * @param os output stream
   */
  void PrintEpochs(wpi::util::raw_ostream& os);

 private:
  bool ShouldPrint();

  static constexpr std::chrono::milliseconds MIN_PRINT_PERIOD{1000};

  wpi::hal::monotonic_clock::time_point m_startTime;
  wpi::hal::monotonic_clock::time_point m_lastEpochsPrintTime;

  wpi::util::StringMap<std::chrono::nanoseconds> m_epochs;
};
}  // namespace wpi
