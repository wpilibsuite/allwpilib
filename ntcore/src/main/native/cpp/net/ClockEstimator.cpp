// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "ClockEstimator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

#include "wpi/util/MathExtras.hpp"

using namespace wpi::tsp;
using State = ClockModel::State;

namespace {
constexpr int64_t SECOND = 1'000'000'000;
constexpr double MAX_DRIFT_PPM = 200;
constexpr int64_t MAX_CORRECTION = 250'000;
constexpr int64_t MAX_RTT = 100'000'000;
constexpr int64_t HOLDOVER_AFTER = SECOND;
constexpr int64_t EXPIRE_AFTER = 3 * SECOND;

// Subtract integer epochs before converting to double, including for clocks
// with more than 53 bits of uptime.
double Difference(int64_t a, int64_t b) {
  int64_t result;
  if (wpi::util::SubOverflow(a, b, result)) {
    return static_cast<double>(a) - static_cast<double>(b);
  }
  return static_cast<double>(result);
}
}  // namespace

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
  return ClockSample{static_cast<int64_t>(t4), offset,
                     static_cast<int64_t>((t4 - t1) - (t3 - t2))};
}

wpi::nt::TimeSyncEventData ClockModel::StatusAt(int64_t now) const {
  nt::TimeSyncEventData status;
  status.state = state;
  status.valid = IsValid();
  status.serverTimeOffset = status.valid ? OffsetAt(now) : 0;
  status.rtt2 = rtt2;
  if (state != State::UNSYNCHRONIZED && state != State::SERVER &&
      now > referenceTime) {
    status.sampleAge = now - referenceTime;
  }
  status.driftPpm = driftPpm;
  status.uncertainty = UncertaintyAt(now);
  return status;
}

int64_t ClockModel::OffsetAt(int64_t localTime) const {
  if (driftPpm == 0 && correction == 0) {
    return offset;
  }
  double seconds = Difference(localTime, referenceTime) / SECOND;
  auto adjustment = std::llround(driftPpm * 1000 * seconds +
                                 correction * std::clamp(seconds, 0.0, 1.0));
  int64_t result;
  if (wpi::util::AddOverflow(offset, static_cast<int64_t>(adjustment),
                             result)) {
    return adjustment > 0 ? INT64_MAX : -INT64_MAX;
  }
  return result;
}

std::optional<int64_t> ClockModel::ToLocal(int64_t serverTime) const {
  // Solve server = local + OffsetAt(local). The bounded clock rate error
  // shrinks each iteration's error by more than three orders of magnitude.
  int64_t estimate = offset;
  int64_t local;
  for (int i = 0; i < 7; ++i) {
    if (wpi::util::SubOverflow(serverTime, estimate, local)) {
      return std::nullopt;
    }
    auto next = OffsetAt(local);
    if (next == estimate) {
      break;
    }
    estimate = next;
  }
  return local;
}

int64_t ClockModel::UncertaintyAt(int64_t now) const {
  if (state == State::SERVER || state == State::UNSYNCHRONIZED) {
    return 0;
  }
  double age = std::max(0.0, Difference(now, referenceTime));
  return uncertainty + std::llround(age * MAX_DRIFT_PPM / 1e6);
}

void ClockEstimator::Invalidate() {
  m_samples.clear();
  m_disagreements = 0;
  m_model.state = State::STALE;
}

bool ClockEstimator::Advance(int64_t now) {
  if (!m_model.IsValid()) {
    return false;
  }
  if (now < m_model.referenceTime ||
      now - m_model.referenceTime >= EXPIRE_AFTER) {
    Invalidate();
    return true;
  }
  if (m_model.state == State::TRACKING &&
      now - m_model.referenceTime >= HOLDOVER_AFTER) {
    m_model.state = State::HOLDOVER;
    return true;
  }
  return false;
}

bool ClockEstimator::Acquire(ClockSample sample) {
  // Use a recent burst. Discard slow exchanges, then require a majority
  // of the five fastest offsets to agree before exposing any timestamp.
  constexpr size_t BURST_SIZE = 8;
  constexpr size_t FASTEST = 5;
  if (!m_samples.empty() && sample.time <= m_samples.back().time) {
    m_samples.clear();
  }
  while (!m_samples.empty() && sample.time - m_samples.front().time > SECOND) {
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
  auto tolerance = std::max<int64_t>(100'000, burst.front().rtt / 2);
  std::sort(burst.begin(), burst.begin() + FASTEST,
            [](auto a, auto b) { return a.offset < b.offset; });
  auto selected = burst[FASTEST / 2];
  auto agrees = [&](const ClockSample& s) {
    return std::abs(Difference(s.offset, selected.offset)) <= tolerance;
  };
  if (std::count_if(burst.begin(), burst.begin() + FASTEST, agrees) < 3) {
    return false;
  }
  m_model = {State::TRACKING, sample.time, selected.offset, selected.rtt / 2};
  m_model.uncertainty = m_model.rtt2;
  m_samples.clear();
  m_samples.push_back(selected);
  return true;
}

bool ClockEstimator::Update(ClockSample sample) {
  bool changed = Advance(sample.time);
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
  if (sample.rtt > bestRtt + std::max<int64_t>(250'000, bestRtt)) {
    return changed;
  }
  auto predicted = m_model.OffsetAt(sample.time);
  auto error = Difference(sample.offset, predicted);
  if (std::abs(error) > std::max<int64_t>(1'000'000, sample.rtt)) {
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
  while (m_samples.size() > 32 ||
         sample.time - m_samples.front().time > 8 * SECOND) {
    m_samples.pop_front();
  }
  double sumX = 0, sumY = 0, sumXX = 0, sumXY = 0;
  for (const auto& s : m_samples) {
    double x = Difference(s.time, sample.time);
    double y = Difference(s.offset, predicted);
    sumX += x;
    sumY += y;
    sumXX += x * x;
    sumXY += x * y;
  }
  double count = m_samples.size();
  double drift = m_model.driftPpm;
  if (count >= 6 && sample.time - m_samples.front().time >= 2 * SECOND) {
    drift = std::clamp(
        1e6 * (count * sumXY - sumX * sumY) / (count * sumXX - sumX * sumX),
        -MAX_DRIFT_PPM, MAX_DRIFT_PPM);
  }
  auto residual = std::llround((sumY - drift * sumX / 1e6) / count);
  // Anchor the next segment exactly on the old estimate. Slew towards the
  // fit over the next second instead of stepping the published clock.
  m_model = {State::TRACKING, sample.time, predicted, sample.rtt / 2, drift};
  m_model.correction =
      std::clamp<int64_t>(residual, -MAX_CORRECTION, MAX_CORRECTION);
  m_model.uncertainty = m_model.rtt2 + std::abs(residual);
  return true;
}
