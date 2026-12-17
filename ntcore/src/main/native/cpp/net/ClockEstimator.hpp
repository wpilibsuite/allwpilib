// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <chrono>
#include <deque>
#include <optional>
#include <vector>

#include "wpi/nt/ntcore_cpp.hpp"

namespace wpi::tsp {

/** Paired readings of the live NT clock and the system steady clock. */
struct ClockReading {
  std::chrono::nanoseconds local;
  std::chrono::nanoseconds steadyOffset{};  // local minus steady

  /** @return Current clock readings, bypassing the NT timestamp cache. */
  static ClockReading Now();
};

/** One four-timestamp measurement. All times are in nanoseconds. */
struct ClockSample {
  std::chrono::nanoseconds time;
  std::chrono::nanoseconds offset;
  std::chrono::nanoseconds rtt;
  std::chrono::nanoseconds steadyOffset{};  // at T1

  /**
   * Computes a measurement from a round trip, excluding server residence.
   *
   * @param t1 Client send time.
   * @param t2 Server receive time.
   * @param t3 Server send time.
   * @param t4 Client receive time.
   * @return Measurement or nullopt for impossible timestamps.
   */
  static std::optional<ClockSample> Measure(uint64_t t1, uint64_t t2,
                                            uint64_t t3, uint64_t t4);
};

/** Snapshot passed from the time-sync loop to the NT loop. */
struct ClockModel {
  using State = nt::TimeSyncEventData::State;
  State state = State::UNSYNCHRONIZED;
  std::chrono::nanoseconds referenceTime{};
  std::chrono::nanoseconds offset{};
  std::chrono::nanoseconds rtt2{};
  double driftPpm = 0;
  std::chrono::nanoseconds correction{};
  std::chrono::nanoseconds uncertainty{};
  std::chrono::nanoseconds steadyOffset{};

  /**
   * Takes a snapshot at the requested instant.
   *
   * @param now Current local and steady clock readings.
   * @return Current estimate and its quality.
   */
  nt::TimeSyncEventData StatusAt(ClockReading now) const;

  /**
   * Evaluates time-based transitions without changing the published model.
   *
   * @param now Current local and steady clock readings.
   * @return The synchronization state at this instant.
   */
  State StateAt(ClockReading now) const;

  /**
   * @param state Synchronization state to check.
   * @return Whether this state permits timestamp translation.
   */
  static bool IsValid(State state) {
    return state != State::UNSYNCHRONIZED && state != State::STALE;
  }

  /** @return Whether the last published state is valid. */
  bool IsValid() const { return IsValid(state); }

  /**
   * Checks the model's state and the age of a UDP estimate.
   *
   * @param now Current local and steady clock readings.
   * @return Whether the model is usable at this instant.
   */
  bool IsValidAt(ClockReading now) const { return IsValid(StateAt(now)); }

  /**
   * Evaluates drift and a gradual phase correction at the given local time.
   *
   * @param localTime Local timestamp in nanoseconds.
   * @return Offset to add to local time, in nanoseconds.
   */
  std::chrono::nanoseconds OffsetAt(std::chrono::nanoseconds localTime) const;

  /**
   * Inverts the mapping for a received value.
   *
   * @param serverTime Server timestamp in nanoseconds.
   * @return Local timestamp in nanoseconds or nullopt on overflow.
   */
  std::optional<int64_t> ToLocal(int64_t serverTime) const;

  /**
   * Estimates error from path delay, residual error and age.
   *
   * @param now Local time in nanoseconds.
   * @return Estimated uncertainty in nanoseconds, not a guaranteed bound.
   */
  std::chrono::nanoseconds UncertaintyAt(std::chrono::nanoseconds now) const;
};

/** Connection-local mapping for outgoing captures on the NT loop. */
class CaptureClock {
 public:
  /**
   * Installs a clock update, preserving mappings across local forward steps.
   *
   * @param model Clock snapshot from the time-sync loop.
   */
  void SetModel(const ClockModel& model);

  /** @return The current clock for live status and incoming values. */
  const ClockModel& GetModel() const { return m_model; }

  /**
   * Checks send readiness and records the first sign of a local step.
   *
   * @param now Current local and steady clock readings.
   * @return Whether application traffic may be sent.
   */
  bool CanSend(ClockReading now);

  /**
   * Evaluates the mapping in effect when the measurement was taken.
   *
   * @param capture Original local capture timestamp.
   * @return Offset to add to the capture timestamp.
   */
  std::chrono::nanoseconds OffsetAt(std::chrono::nanoseconds capture) const;

 private:
  struct PastClock {
    std::chrono::nanoseconds end;
    ClockModel model;
  };

  void ObserveStep(ClockReading now);

  ClockModel m_model;
  std::optional<ClockReading> m_firstAfterStep;
  std::chrono::nanoseconds m_programStart{};
  std::vector<PastClock> m_history;
};

/** Single-threaded clock filter driven entirely by local measurement times. */
class ClockEstimator {
 public:
  /**
   * Processes one measurement, rejecting noisy samples.
   *
   * @param sample Measurement from a validated exchange.
   * @return Whether a new model should be published.
   */
  bool Update(ClockSample sample);

  /**
   * Ages the estimate even when replies stop arriving.
   *
   * @param now Current local and steady clock readings.
   * @return Whether synchronization state changed.
   */
  bool Advance(ClockReading now);

  /** @return The latest model, initially unsynchronized. */
  const ClockModel& GetModel() const { return m_model; }

 private:
  bool Acquire(ClockSample sample);
  void Invalidate();

  ClockModel m_model;
  std::deque<ClockSample> m_samples;
  int m_disagreements = 0;
};

}  // namespace wpi::tsp
