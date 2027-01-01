// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <string>

#include "wpi/drivers/motor/A301Error.hpp"
#include "wpi/drivers/motor/A301StatusSignal.hpp"
#include "wpi/hal/A301.h"
#include "wpi/hardware/bus/CANPort.hpp"
#include "wpi/hardware/motor/MotorController.hpp"
#include "wpi/units/voltage.hpp"
#include "wpi/util/Handle.hpp"

namespace wpi {

/**
 * High-level interface to a FIRST A301 motor controller.
 *
 * Velocity, position, and current control use the controller's built-in
 * closed-loop gains. This API does not expose gain adjustment.
 *
 * Motioncore device ID detection requires at least one enabled status frame.
 * If the initial zero-output command fails, construction issues a warning
 * and the next setpoint can start the repeating command.
 *
 * By default, simulation stores idle mode, inversion, continuous input,
 * absolute encoder range offset and status periods locally. Both resets
 * preserve the simulated CAN ID. A safe reset also preserves idle mode.
 */
class A301 final : public MotorController {
 public:
  /** The factory-default A301 device ID. */
  static constexpr int DEFAULT_DEVICE_ID = HAL_A301_DEFAULT_DEVICE_ID;

  /** A periodic status frame produced by the A301. */
  enum class PeriodicFrame {
    /** Applied output, voltage, current, temperature, and controller state. */
    STATUS_0 = HAL_A301_STATUS_0,
    /** Fault and warning state. */
    STATUS_1 = HAL_A301_STATUS_1,
    /** Relative encoder position and velocity. */
    STATUS_2 = HAL_A301_STATUS_2,
    /** Absolute encoder position. */
    STATUS_3 = HAL_A301_STATUS_3,
  };

  /** A301 gearbox speed variant. */
  enum class GearboxRPM {
    /** The gearbox speed is unknown. */
    UNKNOWN = HAL_A301_GEARBOX_RPM_UNKNOWN,
    /** 200 RPM gearbox. */
    RPM_200 = HAL_A301_GEARBOX_RPM_200,
    /** 500 RPM gearbox. */
    RPM_500 = HAL_A301_GEARBOX_RPM_500,
    /** 1500 RPM gearbox. */
    RPM_1500 = HAL_A301_GEARBOX_RPM_1500,
    /** 5000 RPM gearbox. */
    RPM_5000 = HAL_A301_GEARBOX_RPM_5000,
  };

  /** Neutral behavior when the controller output is zero. */
  enum class IdleMode {
    /** Allow the motor to coast. */
    COAST = HAL_A301_IDLE_MODE_COAST,
    /** Actively brake the motor. */
    BRAKE = HAL_A301_IDLE_MODE_BRAKE,
  };

  /** A301 firmware version information. */
  struct FirmwareVersion {
    uint8_t major{};
    uint8_t minor{};
    uint16_t patch{};
    uint8_t prerelease{};
    uint8_t hardwareRevision{};
    uint32_t raw{};
  };

  /** Active or sticky A301 motor faults. */
  struct Faults {
    bool other{};
    bool motorType{};
    bool sensor{};
    bool can{};
    bool temperature{};
    bool gateDriver{};
    bool escEeprom{};
    bool firmware{};
    bool motorStartup{};
    uint16_t rawBits{};

    /** Constructs an empty fault set. */
    Faults() = default;

    /**
     * Decodes a packed A301 fault bit field.
     *
     * @param faults packed fault bits
     */
    explicit Faults(uint16_t faults);
  };

  /** Active or sticky A301 motor warnings. */
  struct Warnings {
    bool brownout{};
    bool overcurrent{};
    bool escEeprom{};
    bool extEeprom{};
    bool sensor{};
    bool stall{};
    bool hasReset{};
    bool other{};
    bool overvoltage{};
    bool motorLoopSpeed{};
    uint16_t rawBits{};

    /** Constructs an empty warning set. */
    Warnings() = default;

    /**
     * Decodes a packed A301 warning bit field.
     *
     * @param warnings packed warning bits
     */
    explicit Warnings(uint16_t warnings);
  };

  /** Boolean status signal. */
  using BooleanStatusSignal = A301StatusSignal<bool>;
  /** Floating-point status signal. */
  using DoubleStatusSignal = A301StatusSignal<double>;
  /** Fault status signal. */
  using FaultsStatusSignal = A301StatusSignal<Faults>;
  /** Warning status signal. */
  using WarningsStatusSignal = A301StatusSignal<Warnings>;
  /** Gearbox speed status signal. */
  using GearboxRPMStatusSignal = A301StatusSignal<GearboxRPM>;

  /**
   * Constructs an A301 using its factory-default device ID.
   *
   * @param bus CAN bus containing the controller
   */
  explicit A301(CANPort bus);

  /**
   * Constructs an A301.
   *
   * On a Motioncore CAN bus, the connected device ID is automatically
   * detected when possible and the supplied ID is used as a fallback.
   *
   * @param bus CAN bus containing the controller
   * @param deviceId requested device ID
   */
  A301(CANPort bus, int deviceId);

  /**
   * Copy construction is disabled.
   *
   * @param other A301 that would be copied
   */
  A301(const A301& other) = delete;

  /**
   * Copy assignment is disabled.
   *
   * @param other A301 that would be copied
   * @return this object
   */
  A301& operator=(const A301& other) = delete;

  /**
   * Move construction is disabled.
   *
   * @param other A301 that would be moved
   */
  A301(A301&& other) = delete;

  /**
   * Move assignment is disabled.
   *
   * @param other A301 that would be moved
   * @return this object
   */
  A301& operator=(A301&& other) = delete;

  /** Releases the native A301 handle. */
  ~A301() override = default;

  /** @return the CAN bus ID */
  int GetBusId() const;

  /** @return the resolved device ID */
  int GetDeviceId() const;

  /**
   * Checks for a recent, valid sample from any enabled periodic status frame.
   * Each frame uses its telemetry freshness timeout. This sends no CAN
   * requests and returns false if all status frames are disabled.
   *
   * @return true if at least one enabled frame is fresh
   */
  bool IsConnected() const;

  /** @return the controller firmware version */
  FirmwareVersion GetFirmwareVersion() const;

  /** @return the firmware version in human-readable form */
  std::string GetFirmwareString() const;

  /** @return a signal indicating whether an active fault is present */
  BooleanStatusSignal HasActiveFault() const;

  /** @return a signal indicating whether a sticky fault is present */
  BooleanStatusSignal HasStickyFault() const;

  /** @return a signal indicating whether an active warning is present */
  BooleanStatusSignal HasActiveWarning() const;

  /** @return a signal indicating whether a sticky warning is present */
  BooleanStatusSignal HasStickyWarning() const;

  /** @return active motor faults */
  FaultsStatusSignal GetFaults() const;

  /** @return sticky motor faults recorded since they were last cleared */
  FaultsStatusSignal GetStickyFaults() const;

  /** @return active motor warnings */
  WarningsStatusSignal GetWarnings() const;

  /** @return sticky motor warnings recorded since they were last cleared */
  WarningsStatusSignal GetStickyWarnings() const;

  /**
   * Clears active and sticky faults and warnings.
   *
   * @return command status
   */
  A301Error ClearFaults();

  /**
   * Restores defaults except for the CAN ID, idle mode and Hall calibration.
   * The motor must be disabled and stopped.
   *
   * @return command status
   */
  A301Error ResetSafeParameters();

  /**
   * Restores all defaults including the CAN ID, preserving Hall calibration.
   * The motor must be disabled and stopped. If the CAN ID changes, destroy
   * this object and reopen the controller at DEFAULT_DEVICE_ID.
   *
   * @return command status
   */
  A301Error CompleteFactoryReset();

  /** @return the controller input-voltage signal, in volts */
  DoubleStatusSignal GetBusVoltage() const;

  /** @return the applied-output duty-cycle signal */
  DoubleStatusSignal GetAppliedOutput() const;

  /** @return the motor-current signal, in amperes */
  DoubleStatusSignal GetMotorCurrent() const;

  /** @return the motor-temperature signal, in degrees Celsius */
  DoubleStatusSignal GetMotorTemperature() const;

  /** @return the attached gearbox speed-variant signal */
  GearboxRPMStatusSignal GetGearboxRPM() const;

  /** @return the relative encoder-position signal, in motor rotations */
  DoubleStatusSignal GetRelativeEncoderPosition() const;

  /** @return the relative encoder-velocity signal, in RPM */
  DoubleStatusSignal GetEncoderVelocity() const;

  /** @return the absolute encoder-position signal, in rotations */
  DoubleStatusSignal GetAbsoluteEncoderPosition() const;

  /**
   * Sets the relative encoder position.
   *
   * @param position position in motor rotations
   * @return command status
   */
  A301Error SetRelativeEncoderPosition(double position);

  /**
   * Sets the absolute encoder position.
   *
   * @param position position in rotations
   * @return command status
   */
  A301Error SetAbsoluteEncoderPosition(double position);

  /**
   * Sets a velocity setpoint.
   *
   * @param velocity velocity in RPM
   * @return command status
   */
  A301Error SetVelocity(double velocity);

  /**
   * Sets a relative position setpoint using maximum speed.
   *
   * @param position position in motor rotations
   * @return command status
   */
  A301Error SetRelativePosition(double position);

  /**
   * Sets a relative position setpoint with a specific approach speed.
   *
   * A speed less than or equal to zero requests maximum speed.
   *
   * @param position position in motor rotations
   * @param speed approach speed in RPM
   * @return command status
   */
  A301Error SetRelativePositionWithSpeed(double position, double speed);

  /**
   * Sets an absolute position setpoint using maximum speed.
   *
   * @param position absolute position in rotations
   * @return command status
   */
  A301Error SetAbsolutePosition(double position);

  /**
   * Sets an absolute position setpoint with a specific approach speed.
   *
   * A speed less than or equal to zero requests maximum speed.
   *
   * @param position absolute position in rotations
   * @param speed approach speed in RPM
   * @return command status
   */
  A301Error SetAbsolutePositionWithSpeed(double position, double speed);

  /**
   * Sets a motor-current setpoint.
   *
   * @param current current in amperes
   * @return command status
   */
  A301Error SetCurrent(double current);

  /**
   * Sets the idle mode.
   *
   * @param idleMode idle mode
   * @return command status
   */
  A301Error SetIdleMode(IdleMode idleMode);

  /** @return the configured idle mode */
  IdleMode GetIdleMode() const;

  /**
   * Enables continuous input for absolute position control.
   *
   * @return command status
   */
  A301Error EnableAbsolutePositionContinuousInput();

  /**
   * Disables continuous input for absolute position control.
   *
   * @return command status
   */
  A301Error DisableAbsolutePositionContinuousInput();

  /** @return true when absolute position continuous input is enabled */
  bool IsAbsolutePositionContinuousInputEnabled() const;

  /**
   * Sets the absolute encoder range offset.
   *
   * @param offset offset in rotations, from -0.5 to 0.5
   * @return command status
   */
  A301Error SetAbsoluteEncoderRangeOffset(double offset);

  /** @return the absolute encoder range offset in rotations */
  double GetAbsoluteEncoderRangeOffset() const;

  /**
   * Sets the controller duty cycle.
   *
   * @param throttle duty cycle, conventionally from -1.0 to 1.0
   */
  void SetThrottle(double throttle) override;

  /** Commands zero throttle until a new setpoint is sent. */
  void StopMotor();

  /** @return the last accepted duty cycle or voltage normalized to 12 V */
  double GetThrottle() const override;

  /**
   * Sets the requested motor voltage. The A301 protocol encodes the command
   * as a fraction of 12 volts on the duty-cycle frame. The controller handles
   * voltage regulation internally.
   *
   * @param outputVolts voltage setpoint
   */
  void SetVoltage(wpi::units::volt_t outputVolts) override;

  /**
   * Configures motor inversion on the A301. The controller also adjusts the
   * reported encoder position and velocity.
   *
   * @param isInverted true to invert the output
   */
  void SetInverted(bool isInverted) override;

  /** @return true when the A301 reports that motor inversion is enabled */
  bool GetInverted() const override;

  /**
   * Sets a periodic status frame period.
   *
   * A period of zero disables the frame. Its signals retain the last value
   * and timestamp and remain invalid until a new valid packet arrives after
   * re-enabling the frame. The controller may adjust the requested period.
   * Use GetStatusFramePeriod() to retrieve the effective value.
   *
   * @param frame periodic status frame
   * @param periodMs requested period in milliseconds, from 0 to 1000
   * @return this object for method chaining
   */
  A301& SetStatusFramePeriod(PeriodicFrame frame, int periodMs);

  /**
   * Returns the effective periodic status frame period.
   *
   * @param frame periodic status frame
   * @return period in milliseconds
   */
  int GetStatusFramePeriod(PeriodicFrame frame) const;

  /**
   * Sets the fault signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& FaultsPeriodMs(int periodMs);

  /** @return the effective fault signal period in milliseconds */
  int GetFaultsPeriodMs() const;

  /**
   * Sets the warning signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& WarningsPeriodMs(int periodMs);

  /** @return the effective warning signal period in milliseconds */
  int GetWarningsPeriodMs() const;

  /**
   * Sets the bus-voltage signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& BusVoltagePeriodMs(int periodMs);

  /** @return the effective bus-voltage signal period in milliseconds */
  int GetBusVoltagePeriodMs() const;

  /**
   * Sets the applied-output signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& AppliedOutputPeriodMs(int periodMs);

  /** @return the effective applied-output signal period in milliseconds */
  int GetAppliedOutputPeriodMs() const;

  /**
   * Sets the motor-current signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& MotorCurrentPeriodMs(int periodMs);

  /** @return the effective motor-current signal period in milliseconds */
  int GetMotorCurrentPeriodMs() const;

  /**
   * Sets the motor-temperature signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& MotorTemperaturePeriodMs(int periodMs);

  /** @return the effective motor-temperature signal period in milliseconds */
  int GetMotorTemperaturePeriodMs() const;

  /**
   * Sets the relative encoder-position signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& RelativeEncoderPositionPeriodMs(int periodMs);

  /**
   * @return the effective relative encoder-position signal period in
   * milliseconds
   */
  int GetRelativeEncoderPositionPeriodMs() const;

  /**
   * Sets the encoder-velocity signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& EncoderVelocityPeriodMs(int periodMs);

  /** @return the effective encoder-velocity signal period in milliseconds */
  int GetEncoderVelocityPeriodMs() const;

  /**
   * Sets the absolute encoder-position signal period.
   *
   * @param periodMs requested period in milliseconds
   * @return this object for method chaining
   */
  A301& AbsoluteEncoderPositionPeriodMs(int periodMs);

  /**
   * @return the effective absolute encoder-position signal period in
   * milliseconds
   */
  int GetAbsoluteEncoderPositionPeriodMs() const;

 private:
  static constexpr double DEFAULT_POSITION_SPEED = 0.0;

  A301StatusSignal<HAL_A301PeriodicStatus0> GetPeriodicStatus0() const;

  A301StatusSignal<HAL_A301PeriodicStatus1> GetPeriodicStatus1() const;

  A301StatusSignal<HAL_A301PeriodicStatus2> GetPeriodicStatus2() const;

  A301StatusSignal<HAL_A301PeriodicStatus3> GetPeriodicStatus3() const;

  A301Error SetSetpoint(HAL_A301ControlType controlType, double setpoint,
                        double positionSpeed = DEFAULT_POSITION_SPEED);

  wpi::util::Handle<HAL_A301Handle, HAL_FreeA301> m_handle;
  int m_busId{};
  int m_deviceId{};
};

}  // namespace wpi
