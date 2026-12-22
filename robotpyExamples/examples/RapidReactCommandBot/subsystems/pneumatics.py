#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

from commands2 import Command, Subsystem
import wpilib


class Pneumatics(Subsystem):
    """Subsystem for managing the compressor, pressure sensor, etc."""

    def __init__(self) -> None:
        super().__init__()
        # Compressor connected to a PH with a default CAN ID (1)
        self.compressor = wpilib.Compressor(
            wpilib.CANPort.CAN_S0, wpilib.PneumaticsModuleType.REV_PH
        )

    def get_pressure(self) -> float:
        """Query the analog pressure sensor.

        :returns: the measured pressure, in PSI
        """
        # Get the pressure (in PSI) from a REV Analog Pressure Sensor connected to
        # analog channel 0 of the PH.
        return self.compressor.get_pressure()

    def disable_compressor_command(self) -> Command:
        """Disable the compressor closed-loop for as long as the command runs.

        Structured this way as the compressor is enabled by default.

        :returns: command
        """
        return self.start_end(
            # Disable closed-loop mode on the compressor.
            self.compressor.disable,
            # Enable closed-loop mode based on the digital pressure switch connected to the PH.
            # The switch is open when the pressure is over ~120 PSI.
            self.compressor.enable_digital,
        ).with_name("Compressor Disabled")
