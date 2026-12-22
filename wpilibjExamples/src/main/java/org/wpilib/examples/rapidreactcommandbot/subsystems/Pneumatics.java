// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.rapidreactcommandbot.subsystems;

import org.wpilib.command2.Command;
import org.wpilib.command2.SubsystemBase;
import org.wpilib.epilogue.Logged;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.pneumatic.Compressor;
import org.wpilib.hardware.pneumatic.PneumaticsModuleType;

/** Subsystem for managing the compressor, pressure sensor, etc. */
@Logged
public class Pneumatics extends SubsystemBase {
  // Compressor connected to a PH with a default CAN ID (1)
  private final Compressor compressor = new Compressor(CANPort.CAN_S0, PneumaticsModuleType.REV_PH);

  /**
   * Query the analog pressure sensor.
   *
   * @return the measured pressure, in PSI
   */
  public double getPressure() {
    // Get the pressure (in PSI) from a REV Analog Pressure Sensor connected to analog channel 0
    // of the PH.
    return compressor.getPressure();
  }

  /**
   * Disable the compressor closed-loop for as long as the command runs.
   *
   * <p>Structured this way as the compressor is enabled by default.
   *
   * @return command
   */
  public Command disableCompressorCommand() {
    return startEnd(
            // Disable closed-loop mode on the compressor.
            compressor::disable,
            // Enable closed-loop mode based on the digital pressure switch connected to the PH.
            // The switch is open when the pressure is over ~120 PSI.
            compressor::enableDigital)
        .withName("Compressor Disabled");
  }
}
