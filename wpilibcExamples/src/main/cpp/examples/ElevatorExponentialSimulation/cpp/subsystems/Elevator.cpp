// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "subsystems/Elevator.hpp"

#include "wpi/system/RobotController.hpp"
#include "wpi/telemetry/Telemetry.hpp"

Elevator::Elevator() {
  encoder.SetDistancePerPulse(Constants::ARM_ENCODER_DIST_PER_PULSE);
}

void Elevator::SimulationPeriodic() {
  // In this method, we update our simulation of what our elevator is doing
  // First, we set our "inputs" (voltages)
  elevatorSim.SetInput(
      wpi::math::Vectord<1>{motorSim.GetThrottle() *
                            wpi::RobotController::GetBatteryVoltage().value()});

  // Next, we update it. The standard loop time is 20ms.
  elevatorSim.Update(20_ms);

  // Finally, we set our simulated encoder's readings and simulated battery
  // voltage
  encoderSim.SetDistance(elevatorSim.GetPosition().value());
  // SimBattery estimates loaded battery voltages
  wpi::sim::SystemcoreSim::SetVInVoltage(
      wpi::sim::BatterySim::Calculate({elevatorSim.GetSupplyCurrent()}));
}

void Elevator::UpdateTelemetry() {
  // Update the Elevator length based on the simulated elevator height
  elevatorMech2d->SetLength(encoder.GetDistance());

  // Put Mechanism 2d to telemetry
  // To view the Elevator visualization, select Network Tables ->
  // Telemetry
  // -> Elevator Sim
  wpi::telemetry::Log("Elevator Sim", mech2d);
}

void Elevator::ReachGoal(wpi::units::meter_t goal) {
  wpi::math::ExponentialProfile<wpi::units::meters, wpi::units::volts>::State
      goalState{goal, 0_mps};

  auto sample =
      wpi::math::ExponentialProfile<wpi::units::meters,
                                    wpi::units::volts>::Generate(constraints,
                                                                 setpoint,
                                                                 goalState)
          .SampleAt(20_ms);
  wpi::math::ExponentialProfile<wpi::units::meters, wpi::units::volts>::State
      next{sample.position, sample.velocity};

  auto pidOutput =
      controller.Calculate(encoder.GetDistance(), setpoint.position / 1_m);
  auto feedforwardOutput =
      feedforward.Calculate(setpoint.velocity, next.velocity);

  motor.SetVoltage(wpi::units::volt_t{pidOutput} + feedforwardOutput);

  setpoint = next;
}

void Elevator::Reset() {
  setpoint = {encoder.GetDistance() * 1_m, 0_mps};
}

void Elevator::Stop() {
  motor.SetThrottle(0.0);
}
