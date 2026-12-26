// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.button;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import org.wpilib.command3.Trigger;
import org.wpilib.command3.internal.Commandsv3UsageReporting;
import org.wpilib.driverstation.GenericHID;
import org.wpilib.driverstation.HIDDevice;
import org.wpilib.driverstation.POVDirection;

/**
 * A {@link Trigger} that gets its state from a POV on a {@link GenericHID}.
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
public class POVButton extends Trigger {
  /**
   * Creates a POV button for triggering commands.
   *
   * @param joystick The GenericHID object that has the POV
   * @param angle The desired angle
   * @param povNumber The POV number (see {@link GenericHID#getPOV(int)})
   */
  public POVButton(GenericHID joystick, POVDirection angle, int povNumber) {
    super(() -> joystick.getPOV(povNumber) == angle);
    requireNonNullParam(joystick, "joystick", "POVButton");

    Commandsv3UsageReporting.reportCountable(Commandsv3UsageReporting.POV_BUTTON);
  }

  /**
   * Creates a POV button for triggering commands. By default, acts on POV 0
   *
   * @param joystick The GenericHID object that has the POV
   * @param angle The desired angle
   */
  public POVButton(GenericHID joystick, POVDirection angle) {
    this(joystick, angle, 0);
  }

  /**
   * Creates a POV button for triggering commands.
   *
   * @param joystick The HIDDevice object that has the POV
   * @param angle The desired angle
   * @param povNumber The POV number (see {@link GenericHID#getPOV(int)})
   */
  public POVButton(HIDDevice joystick, POVDirection angle, int povNumber) {
    this(requireNonNullParam(joystick, "joystick", "POVButton").getHID(), angle, povNumber);
  }

  /**
   * Creates a POV button for triggering commands. By default, acts on POV 0
   *
   * @param joystick The HIDDevice object that has the POV
   * @param angle The desired angle
   */
  public POVButton(HIDDevice joystick, POVDirection angle) {
    this(joystick, angle, 0);
  }
}
