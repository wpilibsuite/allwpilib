// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import org.wpilib.util.Alert.Level;
import org.wpilib.util.AlertDataJNI;

/** Simulation for alerts. */
public final class AlertSim {
  private AlertSim() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /** Information about an alert. */
  public static class AlertInfo {
    AlertInfo(AlertDataJNI.AlertInfo info) {
      this.group = info.group;
      this.id = info.id;
      this.text = info.text;
      this.activeStartTime = info.activeStartTime;
      this.level =
          switch (info.level) {
            case AlertDataJNI.LEVEL_HIGH -> Level.HIGH;
            case AlertDataJNI.LEVEL_MEDIUM -> Level.MEDIUM;
            case AlertDataJNI.LEVEL_LOW -> Level.LOW;
            default -> throw new IllegalArgumentException("Unknown alert level: " + info.level);
          };
    }

    /** The group of the alert. */
    public final String group;

    /** The alert identifier. */
    public final String id;

    /** The text of the alert. */
    public final String text;

    /** The time the alert became active. 0 if not active. */
    public final long activeStartTime;

    /** The level of the alert (HIGH, MEDIUM, or LOW). */
    public final Level level;

    /**
     * Returns whether the alert is currently active.
     *
     * @return true if the alert is active, false otherwise
     */
    public boolean isActive() {
      return activeStartTime != 0;
    }
  }

  /**
   * Gets the number of alerts. Note: this is not guaranteed to be consistent with the number of
   * alerts returned by {@link #getAll()}.
   *
   * @return the number of alerts
   */
  public static int getCount() {
    return AlertDataJNI.getNumAlerts();
  }

  /**
   * Gets detailed information about each alert (including inactive ones).
   *
   * @return Alerts
   */
  public static AlertInfo[] getAll() {
    AlertDataJNI.AlertInfo[] alertInfos = AlertDataJNI.getAlerts();
    AlertInfo[] infos = new AlertInfo[alertInfos.length];
    for (int i = 0; i < alertInfos.length; i++) {
      infos[i] = new AlertInfo(alertInfos[i]);
    }
    return infos;
  }

  /**
   * Gets detailed information about all active alerts.
   *
   * @return Alerts
   */
  public static AlertInfo[] getActive() {
    AlertInfo[] alertInfos = getAll();
    return java.util.Arrays.stream(alertInfos)
        .filter(info -> info.activeStartTime != 0)
        .toArray(AlertInfo[]::new);
  }

  /** Resets all alert simulation data. */
  public static void resetData() {
    AlertDataJNI.resetData();
  }
}
