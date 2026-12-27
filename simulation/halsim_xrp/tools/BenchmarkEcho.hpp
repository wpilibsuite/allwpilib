// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cstdint>

namespace wpilibxrp::bench {

// Keep one submission time per wire sequence, including across wrap.
// Create a fresh tracker for each connection attempt.
class BenchmarkEcho {
 public:
  /** Record the result of Send, invalidating any older use of this sequence. */
  void Submit(uint16_t sequence, int64_t timeUs, bool accepted) {
    m_submissions[sequence] = accepted ? timeUs + 1 : 0;
  }

  /** Return true only for an echo consistent with a prior accepted control. */
  bool Matches(uint16_t sequence, uint16_t age, int64_t receivedUs) const {
    auto submission = m_submissions[sequence];
    if (submission == 0 || age == UINT16_MAX) {
      return false;
    }
    // The firmware rounds age to the nearest 10 us. An older sample
    // cannot have originated from this submission.
    auto elapsed = receivedUs - (submission - 1);
    return elapsed >= 0 && elapsed + 5 >= age * 10;
  }

 private:
  std::array<int64_t, 65536> m_submissions{};
};

}  // namespace wpilibxrp::bench
