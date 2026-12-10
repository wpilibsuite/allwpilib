// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/base.hpp"
#include "wpi/units/current.hpp"
#include "wpi/units/impedance.hpp"
#include "wpi/units/torque.hpp"
#include "wpi/units/voltage.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::math {

/**
 * Holds the constants for a DC motor.
 */
class WPILIB_DLLEXPORT DCMotor {
 public:
  using radians_per_second_per_volt_t = wpi::units::unit_t<
      wpi::units::compound_unit<wpi::units::radians_per_second,
                                wpi::units::inverse<wpi::units::volt>>>;
  using newton_meters_per_ampere_t =
      wpi::units::unit_t<wpi::units::compound_unit<
          wpi::units::newton_meters, wpi::units::inverse<wpi::units::ampere>>>;

  /// Voltage at which the motor constants were measured.
  wpi::units::volt_t nominalVoltage;

  /// Torque when stalled.
  wpi::units::newton_meter_t stallTorque;

  /// Current draw when stalled.
  wpi::units::ampere_t stallCurrent;

  /// Current draw under no load.
  wpi::units::ampere_t freeCurrent;

  /// Angular velocity under no load.
  wpi::units::radians_per_second_t freeSpeed;

  /// Motor internal resistance.
  wpi::units::ohm_t R;

  /// Motor velocity constant.
  radians_per_second_per_volt_t Kv;

  /// Motor torque constant.
  newton_meters_per_ampere_t Kt;

  /**
   * Constructs a DC motor.
   *
   * @param nominalVoltage Voltage at which the motor constants were measured.
   * @param stallTorque Torque when stalled.
   * @param stallCurrent Current draw when stalled.
   * @param freeCurrent Current draw under no load.
   * @param freeSpeed Angular velocity under no load.
   * @param numMotors Number of motors in a gearbox.
   */
  constexpr DCMotor(wpi::units::volt_t nominalVoltage,
                    wpi::units::newton_meter_t stallTorque,
                    wpi::units::ampere_t stallCurrent,
                    wpi::units::ampere_t freeCurrent,
                    wpi::units::radians_per_second_t freeSpeed,
                    int numMotors = 1)
      : nominalVoltage(nominalVoltage),
        stallTorque(stallTorque * numMotors),
        stallCurrent(stallCurrent * numMotors),
        freeCurrent(freeCurrent * numMotors),
        freeSpeed(freeSpeed),
        R(nominalVoltage / this->stallCurrent),
        Kv(freeSpeed / (nominalVoltage - R * this->freeCurrent)),
        Kt(this->stallTorque / this->stallCurrent) {}

  /**
   * Returns current drawn by motor with given velocity and input voltage.
   *
   * This function does not give the current drawn from the battery. To get the
   * current drawn from the battery, multiply the output of this function by
   * the duty cycle applied to the motor (`voltageInput / supplyVoltage`).
   *
   * @param velocity The current angular velocity of the motor.
   * @param inputVoltage The voltage being applied to the motor.
   */
  constexpr wpi::units::ampere_t Current(
      wpi::units::radians_per_second_t velocity,
      wpi::units::volt_t inputVoltage) const {
    return -1.0 / Kv / R * velocity + 1.0 / R * inputVoltage;
  }

  /**
   * Returns current drawn by motor for a given torque.
   *
   * This function does not give the current drawn from the battery. To get the
   * current drawn from the battery, multiply the output of this function by
   * the duty cycle applied to the motor (`voltageInput / supplyVoltage`).
   *
   * @param torque The torque produced by the motor.
   */
  constexpr wpi::units::ampere_t Current(
      wpi::units::newton_meter_t torque) const {
    return torque / Kt;
  }

  /**
   * Returns torque produced by the motor with a given current.
   *
   * @param current The current drawn by the motor.
   */
  constexpr wpi::units::newton_meter_t Torque(
      wpi::units::ampere_t current) const {
    return current * Kt;
  }

  /**
   * Returns the voltage provided to the motor for a given torque and
   * angular velocity.
   *
   * @param torque The torque produced by the motor.
   * @param velocity The current angular velocity of the motor.
   */
  constexpr wpi::units::volt_t Voltage(
      wpi::units::newton_meter_t torque,
      wpi::units::radians_per_second_t velocity) const {
    return 1.0 / Kv * velocity + 1.0 / Kt * R * torque;
  }

  /**
   * Returns the angular velocity produced by the motor at a given torque and
   * input voltage.
   *
   * @param torque The torque produced by the motor.
   * @param inputVoltage The input voltage provided to the motor.
   */
  constexpr wpi::units::radians_per_second_t Velocity(
      wpi::units::newton_meter_t torque,
      wpi::units::volt_t inputVoltage) const {
    return inputVoltage * Kv - 1.0 / Kt * torque * R * Kv;
  }

  /**
   * Returns a copy of this motor with the given gearbox reduction applied.
   *
   * @param gearboxReduction The gearbox reduction.
   */
  constexpr DCMotor WithReduction(double gearboxReduction) {
    return DCMotor(nominalVoltage, stallTorque * gearboxReduction, stallCurrent,
                   freeCurrent, freeSpeed / gearboxReduction);
  }

  /**
   * Return a gearbox of CIM motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of CIM motors.
   */
  static constexpr DCMotor CIM(int numMotors = 1) {
    return DCMotor(12_V, 2.42_Nm, 133_A, 2.7_A, 5310_rpm, numMotors);
  }

  /**
   * Return a gearbox of MiniCIM motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of MiniCIM motors.
   */
  static constexpr DCMotor MiniCIM(int numMotors = 1) {
    return DCMotor(12_V, 1.41_Nm, 89_A, 3_A, 5840_rpm, numMotors);
  }

  /**
   * Return a gearbox of BAG motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of BAG motors.
   */
  static constexpr DCMotor Bag(int numMotors = 1) {
    return DCMotor(12_V, 0.43_Nm, 53_A, 1.8_A, 13180_rpm, numMotors);
  }

  /**
   * Return a gearbox of Vex 775 Pro motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Vex 775 Pro motors.
   */
  static constexpr DCMotor Vex775Pro(int numMotors = 1) {
    return DCMotor(12_V, 0.71_Nm, 134_A, 0.7_A, 18730_rpm, numMotors);
  }

  /**
   * Return a gearbox of Andymark RS 775-125 motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Andymark RS775-125 motors.
   */
  static constexpr DCMotor AndymarkRs775_125(int numMotors = 1) {
    return DCMotor(12_V, 0.28_Nm, 18_A, 1.6_A, 5800_rpm, numMotors);
  }

  /**
   * Return a gearbox of Banebots RS775 motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Banebots RS775 motors.
   */
  static constexpr DCMotor BanebotsRs775(int numMotors = 1) {
    return DCMotor(12_V, 0.72_Nm, 97_A, 2.7_A, 13050_rpm, numMotors);
  }

  /**
   * Return a gearbox of Andymark 9015 motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Andymark 9015 motors.
   */
  static constexpr DCMotor Andymark9015(int numMotors = 1) {
    return DCMotor(12_V, 0.36_Nm, 71_A, 3.7_A, 14270_rpm, numMotors);
  }

  /**
   * Return a gearbox of Banebots RS550 motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Banebots RS550 motors.
   */
  static constexpr DCMotor BanebotsRs550(int numMotors = 1) {
    return DCMotor(12_V, 0.38_Nm, 84_A, 0.4_A, 19000_rpm, numMotors);
  }

  /**
   * Return a gearbox of NEO brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of NEO motors.
   */
  static constexpr DCMotor Neo(int numMotors = 1) {
    return DCMotor(12_V, 2.6_Nm, 105_A, 1.8_A, 5676_rpm, numMotors);
  }

  /**
   * Return a gearbox of NEO 550 brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of NEO 550 motors.
   */
  static constexpr DCMotor Neo550(int numMotors = 1) {
    return DCMotor(12_V, 0.97_Nm, 100_A, 1.4_A, 11000_rpm, numMotors);
  }

  /**
   * Return a gearbox of Falcon 500 brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Falcon 500 motors.
   */
  static constexpr DCMotor Falcon500(int numMotors = 1) {
    return DCMotor(12_V, 4.69_Nm, 257_A, 1.5_A, 6380_rpm, numMotors);
  }

  /**
   * Return a gearbox of Falcon 500 brushless motors with FOC (Field-Oriented
   * Control) enabled.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Falcon 500 FOC enabled motors.
   */
  static constexpr DCMotor Falcon500Foc(int numMotors = 1) {
    // https://store.ctr-electronics.com/falcon-500-powered-by-talon-fx/
    return DCMotor(12_V, 5.84_Nm, 304_A, 1.5_A, 6080_rpm, numMotors);
  }

  /**
   * Return a gearbox of Romi/TI_RSLK MAX motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Romi/TI_RSLK MAX motors.
   */
  static constexpr DCMotor RomiBuiltIn(int numMotors = 1) {
    // From https://www.pololu.com/product/1520/specs
    return DCMotor(4.5_V, 0.1765_Nm, 1.25_A, 0.13_A, 150_rpm, numMotors);
  }

  /**
   * Return a gearbox of Kraken X60 brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return a gearbox of Kraken X60 motors.
   */
  static constexpr DCMotor KrakenX60(int numMotors = 1) {
    // From https://motors.ctr-electronics.com/dyno/dynometer-testing/
    return DCMotor(12_V, 7.157_Nm, 374.4_A, 2_A, 6065_rpm, numMotors);
  }

  /**
   * Return a gearbox of Kraken X60 brushless motors with FOC (Field-Oriented
   * Control) enabled.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Kraken X60 FOC enabled motors.
   */
  static constexpr DCMotor KrakenX60Foc(int numMotors = 1) {
    // From https://motors.ctr-electronics.com/dyno/dynometer-testing/
    return DCMotor(12_V, 9.362_Nm, 476.1_A, 2_A, 5785_rpm, numMotors);
  }

  /**
   * Return a gearbox of Kraken X44 brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return a gearbox of Kraken X44 motors.
   */
  static constexpr DCMotor KrakenX44(int numMotors = 1) {
    // From https://motors.ctr-electronics.com/dyno/dynometer-testing/
    return DCMotor(12_V, 4.113_Nm, 279.1_A, 2_A, 7758_rpm, numMotors);
  }

  /**
   * Return a gearbox of Kraken X44 brushless motors with FOC (Field-Oriented
   * Control) enabled.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Kraken X44 FOC enabled motors.
   */
  static constexpr DCMotor KrakenX44Foc(int numMotors = 1) {
    // From https://motors.ctr-electronics.com/dyno/dynometer-testing/
    return DCMotor(12_V, 5.011_Nm, 329.2_A, 2_A, 7368_rpm, numMotors);
  }

  /**
   * Return a gearbox of Minion brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of Minion motors.
   */
  static constexpr DCMotor Minion(int numMotors = 1) {
    // From https://motors.ctr-electronics.com/dyno/dynometer-testing/
    return DCMotor(12_V, 3.173_Nm, 211.6_A, 2_A, 7704_rpm, numMotors);
  }

  /**
   * Return a gearbox of NEO Vortex brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return a gearbox of NEO Vortex motors.
   */
  static constexpr DCMotor NeoVortex(int numMotors = 1) {
    // From https://www.revrobotics.com/next-generation-spark-neo/
    return DCMotor(12_V, 3.60_Nm, 211_A, 3.615_A, 6784_rpm, numMotors);
  }

  /**
   * Return a gearbox of NEO 2.0 brushless motors.
   *
   * @param numMotors Number of motors in the gearbox.
   * @return A gearbox of NEO 2.0 motors.
   */
  static constexpr DCMotor Neo2(int numMotors = 1) {
    // From https://docs.revrobotics.com/brushless/neo/2.0
    return DCMotor(12_V, 3.75_Nm, 150_A, 1.8_A, 5676_rpm, numMotors);
  }
};

}  // namespace wpi::math

#include "wpi/math/system/proto/DCMotorProto.hpp"
#include "wpi/math/system/struct/DCMotorStruct.hpp"
