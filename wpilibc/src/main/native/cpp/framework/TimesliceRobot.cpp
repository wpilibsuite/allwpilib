// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/framework/TimesliceRobot.hpp"

#include "wpi/system/Errors.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi;

TimesliceRobot::TimesliceRobot(wpi::units::second_t robotPeriodicAllocation,
                               wpi::units::second_t controllerPeriod)
    : m_nextOffset{robotPeriodicAllocation},
      m_controllerPeriod{controllerPeriod} {
  wpi::util::ReportUsage("Framework", "TimesliceRobot");
}

void TimesliceRobot::Schedule(std::function<void()> func,
                              wpi::units::second_t allocation) {
  if (m_nextOffset + allocation > m_controllerPeriod) {
    throw WPILIB_MakeError(err::Error,
                           "Function scheduled at offset {} with allocation {} "
                           "exceeded controller period of {}\n",
                           m_nextOffset, allocation, m_controllerPeriod);
  }

  AddPeriodic(func, m_controllerPeriod, m_nextOffset);
  m_nextOffset += allocation;
}
