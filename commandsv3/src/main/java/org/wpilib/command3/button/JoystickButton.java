// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.button;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import org.wpilib.command3.Trigger;
import org.wpilib.command3.internal.Commandsv3UsageReporting;
import org.wpilib.driverstation.GenericHID;
import org.wpilib.driverstation.HIDDevice;

/**
 * A {@link Trigger} that gets its state from a {@link GenericHID}.
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
public class JoystickButton extends Trigger {
  /**
   * Creates a joystick button for triggering commands.
   *
   * @param joystick The GenericHID object that has the button (e.g. Joystick, KinectStick, etc)
   * @param buttonNumber The button number (see {@link GenericHID#getRawButton(int) }
   */
  public JoystickButton(GenericHID joystick, int buttonNumber) {
    super(() -> joystick.getRawButton(buttonNumber));
    requireNonNullParam(joystick, "joystick", "JoystickButton");

    Commandsv3UsageReporting.reportCountable(Commandsv3UsageReporting.JOYSTICK_BUTTON);
  }

  /**
   * Creates a joystick button for triggering commands.
   *
   * @param joystick The HIDDevice object that has the button
   * @param buttonNumber The button number (see {@link GenericHID#getRawButton(int) }
   */
  public JoystickButton(HIDDevice joystick, int buttonNumber) {
    this(requireNonNullParam(joystick, "joystick", "JoystickButton").getHID(), buttonNumber);
  }
}
