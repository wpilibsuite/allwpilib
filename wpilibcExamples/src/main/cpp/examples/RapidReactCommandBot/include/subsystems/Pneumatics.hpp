// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/commands2/CommandPtr.hpp"
#include "wpi/commands2/SubsystemBase.hpp"
#include "wpi/hardware/pneumatic/Compressor.hpp"
#include "wpi/hardware/pneumatic/PneumaticsModuleType.hpp"
#include "wpi/units/pressure.hpp"

class Pneumatics : wpi::cmd::SubsystemBase {
 public:
  Pneumatics();
  /** Returns a command that disables the compressor indefinitely. */
  wpi::cmd::CommandPtr DisableCompressorCommand();

  /**
   * Query the analog pressure sensor.
   *
   * @return the measured pressure, in PSI
   */
  wpi::units::pounds_per_square_inch_t GetPressure();

 private:
  // Compressor connected to a PH with a default CAN ID (1)
  wpi::Compressor compressor{wpi::CANPort::CAN_S0,
                             wpi::PneumaticsModuleType::REV_PH};
};
