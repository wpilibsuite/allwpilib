// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <deque>
#include <optional>

#include "wpi/nt/ntcore_cpp.hpp"

namespace wpi::tsp {

/** One four-timestamp measurement. All times are in nanoseconds. */
struct ClockSample {
  int64_t time;
  int64_t offset;
  int64_t rtt;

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
  int64_t referenceTime = 0;
  int64_t offset = 0;
  int64_t rtt2 = 0;
  double driftPpm = 0;
  int64_t correction = 0;
  int64_t uncertainty = 0;

  /**
   * Takes a snapshot at the requested instant.
   *
   * @param now Current local time in nanoseconds.
   * @return Current estimate and its quality.
   */
  nt::TimeSyncEventData StatusAt(int64_t now) const;

  /** @return Whether this model can translate timestamps. */
  bool IsValid() const {
    return state != State::UNSYNCHRONIZED && state != State::STALE;
  }

  /**
   * Evaluates drift and a gradual phase correction at the given local time.
   *
   * @param localTime Local timestamp in nanoseconds.
   * @return Offset to add to local time, in nanoseconds.
   */
  int64_t OffsetAt(int64_t localTime) const;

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
  int64_t UncertaintyAt(int64_t now) const;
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
   * @param now Local time in nanoseconds.
   * @return Whether synchronization state changed.
   */
  bool Advance(int64_t now);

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
