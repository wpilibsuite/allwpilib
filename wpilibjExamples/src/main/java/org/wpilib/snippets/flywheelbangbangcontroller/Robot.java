// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.snippets.flywheelbangbangcontroller;

import static org.wpilib.math.util.UnitConversions.inchesToMeters;
import static org.wpilib.math.util.UnitConversions.lbsToKilograms;
import static org.wpilib.math.util.UnitConversions.rotationsPerMinuteToRadiansPerSecond;

import org.wpilib.drivers.motor.PWMSparkMax;
import org.wpilib.driverstation.Joystick;
import org.wpilib.framework.TimedRobot;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.math.controller.BangBangController;
import org.wpilib.math.controller.SimpleMotorFeedforward;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.system.DCMotor;
import org.wpilib.math.system.LinearSystem;
import org.wpilib.math.system.Models;
import org.wpilib.simulation.FlywheelSim;
import org.wpilib.simulation.QuadratureEncoderSim;
import org.wpilib.system.RobotController;
import org.wpilib.telemetry.Telemetry;
import org.wpilib.tunable.Tunables;

/**
 * This is a sample program to demonstrate the use of a BangBangController with a flywheel to
 * control RPM.
 */
public class Robot extends TimedRobot {
  private static final int MOTOR_PORT = 0;
  private static final int ENCODER_A_CHANNEL = 0;
  private static final int ENCODER_B_CHANNEL = 1;

  // Max setpoint for joystick control in RPM
  private static final double MAX_SETPOINT_VALUE = 6000.0;

  // Joystick to control setpoint
  private final Joystick joystick = new Joystick(0);

  private final PWMSparkMax flywheelMotor = new PWMSparkMax(MOTOR_PORT);
  private final QuadratureEncoder encoder =
      new QuadratureEncoder(ENCODER_A_CHANNEL, ENCODER_B_CHANNEL);

  private final BangBangController bangBangController = new BangBangController();

  // Gains are for example purposes only - must be determined for your own robot!
  public static final double FLYWHEEL_KS = 0.0001; // V
  public static final double FLYWHEEL_KV = 0.000195; // V/RPM
  public static final double FLYWHEEL_KA = 0.0003; // V/(RPM/s)
  private final SimpleMotorFeedforward feedforward =
      new SimpleMotorFeedforward(FLYWHEEL_KS, FLYWHEEL_KV, FLYWHEEL_KA);

  // Simulation classes help us simulate our robot

  // Reduction between motors and encoder, as output over input. If the flywheel
  // spins slower than the motors, this number should be greater than one.
  private static final double FLYWHEEL_GEARING = 1.0;

  // 1/2 MR²
  private static final double FLYWHEEL_MOMENT_OF_INERTIA =
      0.5 * lbsToKilograms(1.5) * Math.pow(inchesToMeters(4), 2);

  private final DCMotor gearbox = DCMotor.getNeo(1);

  private final LinearSystem<N1, N1, N1> plant =
      Models.angularVelocityFromPhysicalConstants(
          gearbox, FLYWHEEL_GEARING, FLYWHEEL_MOMENT_OF_INERTIA);

  private final FlywheelSim flywheelSim = new FlywheelSim(plant, gearbox);
  private final QuadratureEncoderSim encoderSim = new QuadratureEncoderSim(encoder);

  public Robot() {
    // Add bang-bang controller to tunables.
    Tunables.publish("BangBang Controller", bangBangController);
  }

  /** Controls flywheel to a set velocity (RPM) controlled by a joystick. */
  @Override
  public void teleopPeriodic() {
    // Scale setpoint value between 0 and maxSetpointValue
    double setpoint =
        Math.max(
            0.0, joystick.getRawAxis(0) * rotationsPerMinuteToRadiansPerSecond(MAX_SETPOINT_VALUE));

    // Set setpoint and measurement of the bang-bang controller
    double bangOutput = bangBangController.calculate(encoder.getRate(), setpoint) * 12.0;

    // Controls a motor with the output of the BangBang controller and a
    // feedforward. The feedforward is reduced slightly to avoid overspeeding
    // the shooter.
    flywheelMotor.setVoltage(bangOutput + 0.9 * feedforward.calculate(setpoint));

    // Log bang-bang controller to telemetry
    Telemetry.log("BangBang Controller", bangBangController);
  }

  @Override
  public void disabledStart() {
    // This just makes sure that our simulation code knows that the motor's off.
    flywheelMotor.setThrottle(0.0);
  }

  /** Update our simulation. This should be run every robot loop in simulation. */
  @Override
  public void simulationPeriodic() {
    // To update our simulation, we set motor voltage inputs, update the
    // simulation, and write the simulated velocities to our simulated encoder
    flywheelSim.setInputVoltage(flywheelMotor.getThrottle() * RobotController.getBatteryVoltage());
    flywheelSim.update(0.02);
    encoderSim.setRate(flywheelSim.getAngularVelocity());
  }
}
