// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/filter/Debouncer.hpp"

#include <string>

#include "wpi/math/util/MathShared.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi::math;

Debouncer::Debouncer(wpi::units::second_t debounceTime, DebounceType type)
    : m_debounceTime(debounceTime), m_debounceType(type) {
  m_baseline = m_debounceType == DebounceType::FALLING;
  ResetTimer();

  ++instances;
  wpi::util::ReportUsage("Debouncer", std::to_string(instances));
}

void Debouncer::ResetTimer() {
  m_prevTime = wpi::math::MathSharedStore::GetTimestamp();
}

bool Debouncer::HasElapsed() const {
  return wpi::math::MathSharedStore::GetTimestamp() - m_prevTime >=
         m_debounceTime;
}

bool Debouncer::Calculate(bool input) {
  if (input == m_baseline) {
    ResetTimer();
  }

  if (HasElapsed()) {
    if (m_debounceType == DebounceType::BOTH) {
      m_baseline = input;
      ResetTimer();
    }
    return input;
  } else {
    return m_baseline;
  }
}
