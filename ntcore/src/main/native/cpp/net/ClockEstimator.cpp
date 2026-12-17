// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ClockEstimator.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <numeric>

#include "wpi/util/MathExtras.hpp"
#include "wpi/util/timestamp.hpp"

using namespace std::chrono_literals;
using std::chrono::nanoseconds;
using namespace wpi::tsp;
using State = ClockModel::State;

namespace {
using FloatNanoseconds = std::chrono::duration<double, std::nano>;
constexpr double MAX_DRIFT_PPM = 200;
constexpr auto MAX_CORRECTION = 250us;
constexpr auto STEP_THRESHOLD = 1ms;
constexpr auto MAX_RTT = 100ms;
constexpr auto HOLDOVER_AFTER = 1s;
constexpr auto EXPIRE_AFTER = 3s;

// Subtract integer epochs before converting to double, including for clocks
// with more than 53 bits of uptime.
FloatNanoseconds Difference(nanoseconds a, nanoseconds b) {
  nanoseconds::rep result;
  if (wpi::util::SubOverflow(a.count(), b.count(), result)) {
    return FloatNanoseconds{a} - FloatNanoseconds{b};
  }
  return FloatNanoseconds{result};
}

bool ClockStepped(nanoseconds previous, nanoseconds current) {
  // The change in (local - steady) is the difference in elapsed times.
  return std::chrono::abs(Difference(current, previous)) > STEP_THRESHOLD;
}

// Project the first reading after a step onto the old clock. A capture
// later than this could not have preceded the step.
nanoseconds StepBoundary(nanoseconds oldOffset, ClockReading first) {
  nanoseconds::rep step;
  nanoseconds::rep boundary;
  if (wpi::util::SubOverflow(first.steadyOffset.count(), oldOffset.count(),
                             step) ||
      wpi::util::SubOverflow(first.local.count(), step, boundary)) {
    return (nanoseconds::min)();
  }
  // The old clock could still have read exactly this value.
  return nanoseconds{boundary} + 1ns;
}
}  // namespace

ClockReading ClockReading::Now() {
  // Bracket the NT reading and retry once if the thread was preempted.
  auto before = wpi::util::NowDefault();
  for (int attempt = 0;; ++attempt) {
    auto local = wpi::util::Now();
    auto after = wpi::util::NowDefault();
    if (attempt != 0 || nanoseconds{after - before} <= 100us) {
      return {nanoseconds{local},
              nanoseconds{local - std::midpoint(before, after)}};
    }
    before = after;
  }
}

std::optional<ClockSample> ClockSample::Measure(uint64_t t1, uint64_t t2,
                                                uint64_t t3, uint64_t t4) {
  if (t4 > INT64_MAX || t3 > INT64_MAX || t4 < t1 || t3 < t2 ||
      t4 - t1 < t3 - t2) {
    return std::nullopt;
  }
  // Each signed difference fits, but their sum might not.
  auto offset =
      std::midpoint(static_cast<int64_t>(t2) - static_cast<int64_t>(t1),
                    static_cast<int64_t>(t3) - static_cast<int64_t>(t4));
  return ClockSample{nanoseconds{t4}, nanoseconds{offset},
                     nanoseconds{(t4 - t1) - (t3 - t2)}};
}

wpi::nt::TimeSyncEventData ClockModel::StatusAt(ClockReading now) const {
  nt::TimeSyncEventData status;
  status.state = StateAt(now);
  status.valid = IsValid(status.state);
  status.serverTimeOffset = status.valid ? OffsetAt(now.local).count() : 0;
  status.rtt2 = rtt2.count();
  if (state != State::UNSYNCHRONIZED && state != State::SERVER &&
      now.local > referenceTime) {
    status.sampleAge = (now.local - referenceTime).count();
  }
  status.driftPpm = driftPpm;
  status.uncertainty = UncertaintyAt(now.local).count();
  return status;
}

State ClockModel::StateAt(ClockReading now) const {
  if (state != State::TRACKING && state != State::HOLDOVER) {
    return state;
  }
  if (now.local < referenceTime || now.local - referenceTime >= EXPIRE_AFTER ||
      ClockStepped(steadyOffset, now.steadyOffset)) {
    return State::STALE;
  }
  return now.local - referenceTime >= HOLDOVER_AFTER ? State::HOLDOVER : state;
}

nanoseconds ClockModel::OffsetAt(nanoseconds localTime) const {
  if (driftPpm == 0 && correction == 0ns) {
    return offset;
  }
  // One ppm is one microsecond of drift per second.
  auto seconds = Difference(localTime, referenceTime) / 1s;
  std::chrono::duration<double, std::micro> driftPerSecond{driftPpm};
  auto drift = FloatNanoseconds{driftPerSecond} * seconds;
  auto slew = correction * std::clamp(seconds, 0.0, 1.0);
  nanoseconds adjustment{std::llround((drift + slew).count())};
  nanoseconds::rep result;
  if (wpi::util::AddOverflow(offset.count(), adjustment.count(), result)) {
    constexpr auto MAX_OFFSET = (nanoseconds::max)();
    return adjustment > 0ns ? MAX_OFFSET : -MAX_OFFSET;
  }
  return nanoseconds{result};
}

std::optional<int64_t> ClockModel::ToLocal(int64_t serverTime) const {
  // Solve server = local + OffsetAt(local). The bounded clock rate error
  // shrinks each iteration's error by more than three orders of magnitude.
  int64_t estimate = offset.count();
  int64_t local;
  for (int i = 0; i < 7; ++i) {
    if (wpi::util::SubOverflow(serverTime, estimate, local)) {
      return std::nullopt;
    }
    int64_t next = OffsetAt(nanoseconds{local}).count();
    if (next == estimate) {
      break;
    }
    estimate = next;
  }
  return local;
}

nanoseconds ClockModel::UncertaintyAt(nanoseconds now) const {
  if (state == State::SERVER || state == State::UNSYNCHRONIZED) {
    return 0ns;
  }
  auto age =
      (std::max)(FloatNanoseconds::zero(), Difference(now, referenceTime));
  return uncertainty +
         nanoseconds{std::llround(age.count() * MAX_DRIFT_PPM / 1e6)};
}

void CaptureClock::SetModel(const ClockModel& model) {
  constexpr size_t MAX_CLOCK_STEPS = 8;
  if (model.state == State::STALE) {
    // The UDP worker may observe the step before the next send.
    ObserveStep(ClockReading::Now());
  } else if (model.state == State::TRACKING || model.state == State::HOLDOVER) {
    nanoseconds start{wpi::util::GetProgramStartTime()};
    if (m_model.state != State::UNSYNCHRONIZED &&
        Difference(model.steadyOffset, m_model.steadyOffset) > STEP_THRESHOLD) {
      ClockReading first{model.referenceTime, model.steadyOffset};
      if (m_firstAfterStep && m_firstAfterStep->local < first.local &&
          !ClockStepped(m_firstAfterStep->steadyOffset, model.steadyOffset)) {
        first = *m_firstAfterStep;
      }
      auto end = StepBoundary(m_model.steadyOffset, first);
      // SetNowImpl records the first timestamp of a replacement clock.
      // A program restart alone does not establish a clock step.
      if (start != m_programStart && start > m_model.referenceTime &&
          start <= first.local) {
        end = start;
      }
      if (m_history.size() == MAX_CLOCK_STEPS) {
        m_history.erase(m_history.begin());
      }
      // STALE retains the last fit, including its drift and pending slew.
      m_history.push_back({end, m_model});
    }
    m_firstAfterStep.reset();
    m_programStart = start;
  }
  m_model = model;
}

bool CaptureClock::CanSend(ClockReading now) {
  if (m_model.IsValidAt(now)) {
    return true;
  }
  ObserveStep(now);
  return false;
}

void CaptureClock::ObserveStep(ClockReading now) {
  if (!m_firstAfterStep && m_model.state != State::UNSYNCHRONIZED &&
      Difference(now.steadyOffset, m_model.steadyOffset) > STEP_THRESHOLD) {
    m_firstAfterStep = now;
  }
}

nanoseconds CaptureClock::OffsetAt(nanoseconds capture) const {
  const auto* clock = &m_model;
  for (auto it = m_history.rbegin(); it != m_history.rend(); ++it) {
    if (capture >= it->end) {
      break;
    }
    clock = &it->model;
  }
  return clock->OffsetAt(capture);
}

void ClockEstimator::Invalidate() {
  m_samples.clear();
  m_disagreements = 0;
  m_model.state = State::STALE;
}

bool ClockEstimator::Advance(ClockReading now) {
  auto state = m_model.StateAt(now);
  if (state == m_model.state) {
    return false;
  }
  if (state == State::STALE) {
    Invalidate();
  } else {
    m_model.state = state;
  }
  return true;
}

bool ClockEstimator::Acquire(ClockSample sample) {
  // Use a recent burst. Discard slow exchanges, then require a majority
  // of the five fastest offsets to agree before exposing any timestamp.
  constexpr size_t BURST_SIZE = 8;
  constexpr size_t FASTEST = 5;
  if (!m_samples.empty()) {
    // Never combine samples from opposite sides of a local clock step.
    if (sample.time < m_samples.back().time ||
        ClockStepped(m_samples.front().steadyOffset, sample.steadyOffset)) {
      m_samples.clear();
    } else if (sample.time == m_samples.back().time) {
      return false;
    }
  }
  while (!m_samples.empty() && sample.time - m_samples.front().time > 1s) {
    m_samples.pop_front();
  }
  m_samples.push_back(sample);
  if (m_samples.size() < BURST_SIZE) {
    return false;
  }
  std::array<ClockSample, BURST_SIZE> burst;
  std::copy(m_samples.begin(), m_samples.end(), burst.begin());
  m_samples.pop_front();
  std::ranges::sort(burst, {}, &ClockSample::rtt);
  auto tolerance = std::max<nanoseconds>(100us, burst.front().rtt / 2);
  std::sort(burst.begin(), burst.begin() + FASTEST,
            [](auto a, auto b) { return a.offset < b.offset; });
  auto selected = burst[FASTEST / 2];
  auto agrees = [&](const ClockSample& s) {
    return std::chrono::abs(Difference(s.offset, selected.offset)) <= tolerance;
  };
  if (std::count_if(burst.begin(), burst.begin() + FASTEST, agrees) < 3) {
    return false;
  }
  m_model = {State::TRACKING, sample.time, selected.offset, selected.rtt / 2};
  m_model.steadyOffset = sample.steadyOffset;
  m_model.uncertainty = m_model.rtt2;
  m_samples.clear();
  m_samples.push_back(selected);
  return true;
}

bool ClockEstimator::Update(ClockSample sample) {
  bool changed = Advance({sample.time, sample.steadyOffset});
  if (sample.rtt > MAX_RTT) {
    return changed;
  }
  if (!m_model.IsValid()) {
    return Acquire(sample) || changed;
  }
  if (sample.time == m_model.referenceTime) {
    return changed;
  }

  auto bestRtt =
      std::ranges::min_element(m_samples, {}, &ClockSample::rtt)->rtt;
  if (sample.rtt > bestRtt + std::max<nanoseconds>(250us, bestRtt)) {
    return changed;
  }
  auto predicted = m_model.OffsetAt(sample.time);
  auto error = Difference(sample.offset, predicted);
  if (std::chrono::abs(error) >
      std::max<nanoseconds>(STEP_THRESHOLD, sample.rtt)) {
    if (++m_disagreements < 3) {
      return changed;
    }
    // A clock step needs a fresh burst, never a step in a valid estimate.
    Invalidate();
    Acquire(sample);
    return true;
  }
  m_disagreements = 0;

  // Fit offset versus local time over recent low-delay samples. Center both
  // axes on the newest prediction to keep absolute epochs out of the fit.
  m_samples.push_back(sample);
  while (m_samples.size() > 32 || sample.time - m_samples.front().time > 8s) {
    m_samples.pop_front();
  }
  double sumX = 0, sumY = 0, sumXX = 0, sumXY = 0;
  for (const auto& s : m_samples) {
    double x = Difference(s.time, sample.time).count();
    double y = Difference(s.offset, predicted).count();
    sumX += x;
    sumY += y;
    sumXX += x * x;
    sumXY += x * y;
  }
  double count = m_samples.size();
  double drift = m_model.driftPpm;
  if (count >= 6 && sample.time - m_samples.front().time >= 2s) {
    drift = std::clamp(
        1e6 * (count * sumXY - sumX * sumY) / (count * sumXX - sumX * sumX),
        -MAX_DRIFT_PPM, MAX_DRIFT_PPM);
  }
  nanoseconds residual{std::llround((sumY - drift * sumX / 1e6) / count)};
  // Anchor the next segment exactly on the old estimate. Slew towards the
  // fit over the next second instead of stepping the published clock.
  m_model = {State::TRACKING, sample.time, predicted, sample.rtt / 2, drift};
  m_model.steadyOffset = sample.steadyOffset;
  m_model.correction =
      std::clamp<nanoseconds>(residual, -MAX_CORRECTION, MAX_CORRECTION);
  m_model.uncertainty = m_model.rtt2 + std::chrono::abs(residual);
  return true;
}
