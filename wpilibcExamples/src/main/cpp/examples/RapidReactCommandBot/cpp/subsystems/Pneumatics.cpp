// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "subsystems/Pneumatics.hpp"

Pneumatics::Pneumatics() {}

wpi::cmd::CommandPtr Pneumatics::DisableCompressorCommand() {
  return StartEnd(
      [&] {
        // Disable closed-loop mode on the compressor.
        compressor.Disable();
      },
      [&] {
        // Enable closed-loop mode based on the digital pressure switch
        // connected to the PH. The switch is open when the pressure is over
        // ~120 PSI.
        compressor.EnableDigital();
      });
}

wpi::units::pounds_per_square_inch_t Pneumatics::GetPressure() {
  // Get the pressure (in PSI) from a REV Analog Pressure Sensor connected
  // to analog channel 0 of the PH.
  return compressor.GetPressure();
}
