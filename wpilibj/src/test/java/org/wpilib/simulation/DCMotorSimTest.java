// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import static org.junit.jupiter.api.Assertions.assertEquals;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.math.controller.PIDController;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.system.DCMotor;
import org.wpilib.math.system.LinearSystem;
import org.wpilib.math.system.Models;
import org.wpilib.system.RobotController;

class DCMotorSimTest {
  @Test
  void testVoltageSteadyState() {
    SystemcoreSim.resetData();

    DCMotor gearbox = DCMotor.getNeo(1);
    LinearSystem<N2, N1, N2> plant =
        Models.angularPositionFromPhysicalConstants(gearbox, 0.0005, 1);
    DCMotorSim sim = new DCMotorSim(plant, gearbox);

    try (var motor = new TestPWMMotorController(0);
        var encoder = new QuadratureEncoder(0, 1)) {
      var encoderSim = new QuadratureEncoderSim(encoder);
      encoderSim.resetData();

      for (int i = 0; i < 100; i++) {
        motor.setVoltage(12);

        // ------ SimulationPeriodic() happens after user code -------
        SystemcoreSim.setVInVoltage(
            BatterySim.calculateDefaultBatteryLoadedVoltage(sim.getSupplyCurrent()));
        sim.setInputVoltage(motor.getThrottle() * RobotController.getBatteryVoltage());
        sim.update(0.020);
        encoderSim.setRate(sim.getAngularVelocity());
      }

      assertEquals(gearbox.Kv * 12, encoder.getRate(), 0.1);

      for (int i = 0; i < 100; i++) {
        motor.setVoltage(0);

        // ------ SimulationPeriodic() happens after user code -------
        SystemcoreSim.setVInVoltage(
            BatterySim.calculateDefaultBatteryLoadedVoltage(sim.getSupplyCurrent()));
        sim.setInputVoltage(motor.getThrottle() * RobotController.getBatteryVoltage());
        sim.update(0.020);
        encoderSim.setRate(sim.getAngularVelocity());
      }

      assertEquals(0, encoder.getRate(), 0.1);
    }
  }

  @Test
  void testPositionFeedbackControl() {
    SystemcoreSim.resetData();

    DCMotor gearbox = DCMotor.getNeo(1);
    LinearSystem<N2, N1, N2> plant =
        Models.angularPositionFromPhysicalConstants(gearbox, 0.0005, 1);
    DCMotorSim sim = new DCMotorSim(plant, gearbox);

    try (var motor = new TestPWMMotorController(0);
        var encoder = new QuadratureEncoder(0, 1)) {
      var controller = new PIDController(0.04, 0.0, 0.001);
      var encoderSim = new QuadratureEncoderSim(encoder);
      encoderSim.resetData();

      for (int i = 0; i < 140; i++) {
        motor.setThrottle(controller.calculate(encoder.getDistance(), 750));

        // ------ SimulationPeriodic() happens after user code -------
        SystemcoreSim.setVInVoltage(
            BatterySim.calculateDefaultBatteryLoadedVoltage(sim.getSupplyCurrent()));
        sim.setInputVoltage(motor.getThrottle() * RobotController.getBatteryVoltage());
        sim.update(0.020);
        encoderSim.setDistance(sim.getAngularPosition());
        encoderSim.setRate(sim.getAngularVelocity());
      }

      assertEquals(750, encoder.getDistance(), 1.0);
      assertEquals(0, encoder.getRate(), 0.1);
    }
  }
}
