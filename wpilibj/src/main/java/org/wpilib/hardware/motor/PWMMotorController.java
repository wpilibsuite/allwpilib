// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.motor;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.ArrayList;
import java.util.List;
import org.wpilib.hardware.discrete.PWM;
import org.wpilib.hardware.hal.SimDevice;
import org.wpilib.hardware.hal.SimDevice.Direction;
import org.wpilib.hardware.hal.SimDouble;
import org.wpilib.system.RobotController;
import org.wpilib.telemetry.TelemetryLoggable;
import org.wpilib.telemetry.TelemetryTable;

/** Common base class for all PWM Motor Controllers. */
public abstract class PWMMotorController extends MotorSafety
    implements MotorController, TelemetryLoggable, AutoCloseable {
  private boolean m_isInverted;
  private final ArrayList<PWMMotorController> m_followers = new ArrayList<>();
  private PWMMotorController m_leader;

  /** PWM instances for motor controller. */
  protected PWM m_pwm;

  private SimDevice m_simDevice;
  private SimDouble m_simThrottle;

  private boolean m_eliminateDeadband;
  private int m_minPwm;
  private int m_deadbandMinPwm;
  private int m_centerPwm;
  private int m_deadbandMaxPwm;
  private int m_maxPwm;

  /**
   * Constructor.
   *
   * @param channel The SmartIO channel that the controller is attached to.
   */
  protected PWMMotorController(final int channel) {
    m_pwm = new PWM(channel);

    m_simDevice = SimDevice.create("PWMMotorController", channel);
    if (m_simDevice != null) {
      m_simThrottle = m_simDevice.createDouble("Throttle", Direction.OUTPUT, 0.0);
      m_pwm.setSimDevice(m_simDevice);
    }
  }

  /** Free the resource associated with the PWM channel and set the value to 0. */
  @Override
  public void close() {
    unfollow();
    if (m_pwm != null) {
      setThrottle(0);
      m_pwm.close();
    }
    for (var follower : m_followers) {
      follower.m_leader = null;
    }
    m_followers.clear();

    if (m_simDevice != null) {
      m_simDevice.close();
      m_simDevice = null;
      m_simThrottle = null;
    }
  }

  private int getMinPositivePwm() {
    if (m_eliminateDeadband) {
      return m_deadbandMaxPwm;
    } else {
      return m_centerPwm + 1;
    }
  }

  private int getMaxNegativePwm() {
    if (m_eliminateDeadband) {
      return m_deadbandMinPwm;
    } else {
      return m_centerPwm - 1;
    }
  }

  private int getPositiveScaleFactor() {
    return m_maxPwm - getMinPositivePwm();
  }

  private int getNegativeScaleFactor() {
    return getMaxNegativePwm() - m_minPwm;
  }

  /**
   * Takes a duty cycle from -1 to 1 (the sign indicates direction), and outputs it in the
   * microsecond format.
   *
   * @param dutyCycle The duty cycle between -1 and 1 (sign indicates direction).
   */
  protected final void setDutyCycleInternal(double dutyCycle) {
    if (Double.isFinite(dutyCycle)) {
      dutyCycle = Math.clamp(dutyCycle, -1.0, 1.0);
    } else {
      dutyCycle = 0.0;
    }

    if (m_simThrottle != null) {
      m_simThrottle.set(dutyCycle);
    }

    int rawValue;
    if (dutyCycle == 0.0) {
      rawValue = m_centerPwm;
    } else if (dutyCycle > 0.0) {
      rawValue = (int) Math.round(dutyCycle * getPositiveScaleFactor()) + getMinPositivePwm();
    } else {
      rawValue = (int) Math.round(dutyCycle * getNegativeScaleFactor()) + getMaxNegativePwm();
    }

    m_pwm.setPulseTimeMicroseconds(rawValue);
  }

  /**
   * Gets the duty cycle from -1 to 1 (the sign indicates direction), from the currently set pulse
   * time.
   *
   * @return motor controller duty cycle
   */
  protected final double getDutyCycleInternal() {
    int rawValue = m_pwm.getPulseTimeMicroseconds();

    if (rawValue == 0) {
      return 0.0;
    } else if (rawValue > m_maxPwm) {
      return 1.0;
    } else if (rawValue < m_minPwm) {
      return -1.0;
    } else if (rawValue > getMinPositivePwm()) {
      return (rawValue - getMinPositivePwm()) / (double) getPositiveScaleFactor();
    } else if (rawValue < getMaxNegativePwm()) {
      return (rawValue - getMaxNegativePwm()) / (double) getNegativeScaleFactor();
    } else {
      return 0.0;
    }
  }

  /**
   * Sets the bounds in microseconds for the controller.
   *
   * @param maxPwm maximum
   * @param deadbandMaxPwm deadband max
   * @param centerPwm center
   * @param deadbandMinPwm deadband min
   * @param minPwm minimum
   */
  protected final void setBoundsMicroseconds(
      int maxPwm, int deadbandMaxPwm, int centerPwm, int deadbandMinPwm, int minPwm) {
    m_maxPwm = maxPwm;
    m_deadbandMaxPwm = deadbandMaxPwm;
    m_centerPwm = centerPwm;
    m_deadbandMinPwm = deadbandMinPwm;
    m_minPwm = minPwm;
  }

  @Override
  public void setThrottle(double throttle) {
    if (m_isInverted) {
      throttle = -throttle;
    }
    setDutyCycleInternal(throttle);

    for (var follower : m_followers) {
      follower.setThrottle(throttle);
    }

    feed();
  }

  @Override
  public double getThrottle() {
    return getDutyCycleInternal() * (m_isInverted ? -1.0 : 1.0);
  }

  /**
   * Gets the voltage output of the motor controller, nominally between -12 V and 12 V.
   *
   * @return The voltage of the motor controller, nominally between -12 V and 12 V.
   */
  public double getVoltage() {
    return getThrottle() * RobotController.getBatteryVoltage();
  }

  @Override
  public void setInverted(boolean isInverted) {
    m_isInverted = isInverted;
  }

  @Override
  public boolean getInverted() {
    return m_isInverted;
  }

  @Override
  protected void stopMotor() {
    m_pwm.setDisabled();

    if (m_simThrottle != null) {
      m_simThrottle.set(0.0);
    }

    for (var follower : m_followers) {
      follower.stopMotor();
    }
  }

  @Override
  protected String getDescription() {
    return "PWM " + getChannel();
  }

  /**
   * Gets the backing PWM handle.
   *
   * @return The pwm handle.
   */
  public int getPwmHandle() {
    return m_pwm.getHandle();
  }

  /**
   * Gets the PWM channel number.
   *
   * @return The channel number.
   */
  public int getChannel() {
    return m_pwm.getChannel();
  }

  /**
   * Optionally eliminate the deadband from a motor controller.
   *
   * @param eliminateDeadband If true, set the motor curve for the motor controller to eliminate the
   *     deadband in the middle of the range. Otherwise, keep the full range without modifying any
   *     values.
   */
  public void enableDeadbandElimination(boolean eliminateDeadband) {
    m_eliminateDeadband = eliminateDeadband;
  }

  private String getFollowerStringCycle(List<Integer> visitedChannels) {
    var str = new StringBuilder();
    boolean first = true;
    for (int channel : visitedChannels) {
      if (first) {
        str.append(channel);
        first = false;
        continue;
      }
      str.append(" -> ").append(channel);
    }
    return str.toString();
  }

  private void validateFollowerConfiguration(List<Integer> visitedChannels) {
    if (m_leader != null) {
      if (!visitedChannels.contains(m_leader.getChannel())) {
        visitedChannels.add(m_leader.getChannel());
      } else {
        throw new IllegalArgumentException(
            "Follower cycle detected: " + getFollowerStringCycle(visitedChannels));
      }
      m_leader.validateFollowerConfiguration(visitedChannels);
    }
  }

  /**
   * Make this PWM motor controller follow the output of the given one.
   *
   * <p>If this motor controller is already following another one, it stops following that one
   * first.
   *
   * @param leader The motor controller to follow.
   * @throws NullPointerException if leader is null.
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public void follow(PWMMotorController leader) {
    requireNonNullParam(leader, "leader", "follow");

    if (getChannel() == leader.getChannel()) {
      throw new IllegalArgumentException("Cannot follow self!");
    }
    if (m_leader == leader) {
      return;
    }
    var channels = new ArrayList<Integer>();
    channels.add(getChannel());
    channels.add(leader.getChannel());
    leader.validateFollowerConfiguration(channels);
    unfollow();
    leader.m_followers.add(this);
    m_leader = leader;
  }

  /**
   * Stop following the current leader and stops the motor. Does nothing if this motor controller
   * isn't following another one.
   */
  public void unfollow() {
    if (m_leader != null) {
      m_leader.m_followers.remove(this);
      m_leader = null;
      setThrottle(0);
    }
  }

  @Override
  public void logTo(TelemetryTable table) {
    table.log("Value", getThrottle());
  }

  @Override
  public String getTelemetryType() {
    return "Motor Controller";
  }
}
