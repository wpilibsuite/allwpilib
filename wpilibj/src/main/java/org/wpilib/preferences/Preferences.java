// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.preferences;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.Collection;
import java.util.EnumSet;
import org.wpilib.networktables.MultiSubscriber;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableEntry;
import org.wpilib.networktables.NetworkTableEvent;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.networktables.NetworkTableListener;
import org.wpilib.networktables.StringPublisher;
import org.wpilib.networktables.StringTopic;
import org.wpilib.networktables.Topic;
import org.wpilib.util.UsageReporting;

/**
 * The preferences class provides a relatively simple way to save important values to the Systemcore
 * to access the next time the Systemcore is booted.
 *
 * <p>This class loads and saves from a file inside the Systemcore. The user can not access the file
 * directly, but may modify values at specific fields which will then be automatically saved to the
 * file by the NetworkTables server.
 *
 * <p>This class is thread safe.
 *
 * <p>This will also interact with {@link NetworkTable} by creating a table called "Preferences"
 * with all the key-value pairs.
 */
public final class Preferences {
  /** The Preferences table name. */
  private static final String TABLE_NAME = "Preferences";

  private static final String SMART_DASHBOARD_TYPE = "RobotPreferences";

  /** The network table. */
  private static NetworkTable m_table;

  private static StringPublisher m_typePublisher;
  private static MultiSubscriber m_tableSubscriber;
  private static NetworkTableListener m_listener;
  private static boolean m_supportLegacyDashboards = true;

  /** Creates a preference class. */
  private Preferences() {}

  static {
    setNetworkTableInstance(NetworkTableInstance.getDefault());
    UsageReporting.reportUsage("Preferences", "");
  }

  /**
   * Set the NetworkTable instance used for entries. For testing purposes; use with caution.
   *
   * @param inst NetworkTable instance
   */
  public static synchronized void setNetworkTableInstance(NetworkTableInstance inst) {
    NetworkTable table = inst.getTable(TABLE_NAME);
    if (table.equals(m_table)) {
      return;
    }
    m_table = table;

    if (m_typePublisher != null) {
      m_typePublisher.close();
    }
    m_typePublisher =
        m_table
            .getStringTopic(".type")
            .publishEx(
                StringTopic.TYPE_STRING, "{\"SmartDashboard\":\"" + SMART_DASHBOARD_TYPE + "\"}");
    m_typePublisher.set(SMART_DASHBOARD_TYPE);

    if (m_supportLegacyDashboards) {
      // Create listener to set all Preferences values to persistent
      // (for backwards compatibility with old dashboards).
      installTopicPersistingListener(true);
    }
  }

  /**
   * Enables or disables support for dashboards that create Preferences topics outside of the
   * Preferences APIs.
   *
   * <p>Legacy dashboard support is enabled by default. In future releases of WPILIb, it might
   * change to be disabled by default.
   *
   * @param enable Whether legacy dashboard support should be enabled
   * @return Whether legacy dashboard support was enabled when this method was called
   */
  public static synchronized boolean enableLegacyDashboardSupport(boolean enable) {
    boolean wasEnabled = m_supportLegacyDashboards;
    if (wasEnabled != enable) {
      installTopicPersistingListener(enable);
      m_supportLegacyDashboards = enable;
    }
    return wasEnabled;
  }

  /**
   * Creates a listener that update all Preference topics to be persistent.
   *
   * <p>Closes previously-installed listener and subscriber (if any).
   *
   * <p>This is done for backwards compatibility with old dashboards.
   *
   * @param install Whether to install a new listener.
   */
  private static synchronized void installTopicPersistingListener(boolean install) {
    if (m_tableSubscriber != null) {
      m_tableSubscriber.close();
    }
    if (m_listener != null) {
      m_listener.close();
    }
    if (!install) {
      m_tableSubscriber = null;
      m_listener = null;
      return;
    }

    // Subscribe to all Preferences; this ensures we get the latest values
    // ahead of a getter call.
    NetworkTableInstance inst = m_table.getInstance();
    m_tableSubscriber = new MultiSubscriber(inst, new String[] {m_table.getPath() + "/"});

    Topic typePublisherTopic = m_typePublisher.getTopic();
    m_listener =
        NetworkTableListener.createListener(
            m_tableSubscriber,
            EnumSet.of(NetworkTableEvent.Kind.IMMEDIATE, NetworkTableEvent.Kind.PUBLISH),
            event -> {
              if (event.topicInfo != null) {
                Topic topic = event.topicInfo.getTopic();
                if (!topic.equals(typePublisherTopic)) {
                  topic.setPersistent(true);
                }
              }
            });
  }

  /**
   * Gets the network table used for preferences entries.
   *
   * @return the network table used for preferences entries
   */
  public static NetworkTable getNetworkTable() {
    return m_table;
  }

  /**
   * Gets the preferences keys.
   *
   * @return a collection of the keys
   */
  public static Collection<String> getKeys() {
    return m_table.getKeys();
  }

  /**
   * Puts the given string into the preferences table.
   *
   * @param key the key
   * @param value the value
   * @throws NullPointerException if value is null
   */
  public static void setString(String key, String value) {
    requireNonNullParam(value, "value", "setString");

    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setString(value);
    entry.setPersistent();
  }

  /**
   * Puts the given string into the preferences table if it doesn't already exist.
   *
   * @param key The key
   * @param value The value
   */
  public static void initString(String key, String value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDefaultString(value);
    entry.setPersistent();
  }

  /**
   * Puts the given int into the preferences table.
   *
   * @param key the key
   * @param value the value
   */
  public static void setInt(String key, int value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDouble(value);
    entry.setPersistent();
  }

  /**
   * Puts the given int into the preferences table if it doesn't already exist.
   *
   * @param key The key
   * @param value The value
   */
  public static void initInt(String key, int value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDefaultDouble(value);
    entry.setPersistent();
  }

  /**
   * Puts the given double into the preferences table.
   *
   * @param key the key
   * @param value the value
   */
  public static void setDouble(String key, double value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDouble(value);
    entry.setPersistent();
  }

  /**
   * Puts the given double into the preferences table if it doesn't already exist.
   *
   * @param key The key
   * @param value The value
   */
  public static void initDouble(String key, double value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDefaultDouble(value);
    entry.setPersistent();
  }

  /**
   * Puts the given float into the preferences table.
   *
   * @param key the key
   * @param value the value
   */
  public static void setFloat(String key, float value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDouble(value);
    entry.setPersistent();
  }

  /**
   * Puts the given float into the preferences table if it doesn't already exist.
   *
   * @param key The key
   * @param value The value
   */
  public static void initFloat(String key, float value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDefaultDouble(value);
    entry.setPersistent();
  }

  /**
   * Puts the given boolean into the preferences table.
   *
   * @param key the key
   * @param value the value
   */
  public static void setBoolean(String key, boolean value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setBoolean(value);
    entry.setPersistent();
  }

  /**
   * Puts the given boolean into the preferences table if it doesn't already exist.
   *
   * @param key The key
   * @param value The value
   */
  public static void initBoolean(String key, boolean value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDefaultBoolean(value);
    entry.setPersistent();
  }

  /**
   * Puts the given long into the preferences table.
   *
   * @param key the key
   * @param value the value
   */
  public static void setLong(String key, long value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setInteger(value);
    entry.setPersistent();
  }

  /**
   * Puts the given long into the preferences table if it doesn't already exist.
   *
   * @param key The key
   * @param value The value
   */
  public static void initLong(String key, long value) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.setDefaultInteger(value);
    entry.setPersistent();
  }

  /**
   * Returns whether there is a key with the given name.
   *
   * @param key the key
   * @return if there is a value at the given key
   */
  public static boolean containsKey(String key) {
    return m_table.containsKey(key);
  }

  /**
   * Remove a preference.
   *
   * @param key the key
   */
  public static void remove(String key) {
    NetworkTableEntry entry = m_table.getEntry(key);
    entry.clearPersistent();
    entry.unpublish();
  }

  /** Remove all preferences. */
  public static void removeAll() {
    for (String key : m_table.getKeys()) {
      if (!".type".equals(key)) {
        remove(key);
      }
    }
  }

  /**
   * Returns the string at the given key. If this table does not have a value for that position,
   * then the given backup value will be returned.
   *
   * @param key the key
   * @param backup the value to return if none exists in the table
   * @return either the value in the table, or the backup
   */
  public static String getString(String key, String backup) {
    return m_table.getEntry(key).getString(backup);
  }

  /**
   * Returns the int at the given key. If this table does not have a value for that position, then
   * the given backup value will be returned.
   *
   * @param key the key
   * @param backup the value to return if none exists in the table
   * @return either the value in the table, or the backup
   */
  public static int getInt(String key, int backup) {
    return (int) m_table.getEntry(key).getDouble(backup);
  }

  /**
   * Returns the double at the given key. If this table does not have a value for that position,
   * then the given backup value will be returned.
   *
   * @param key the key
   * @param backup the value to return if none exists in the table
   * @return either the value in the table, or the backup
   */
  public static double getDouble(String key, double backup) {
    return m_table.getEntry(key).getDouble(backup);
  }

  /**
   * Returns the boolean at the given key. If this table does not have a value for that position,
   * then the given backup value will be returned.
   *
   * @param key the key
   * @param backup the value to return if none exists in the table
   * @return either the value in the table, or the backup
   */
  public static boolean getBoolean(String key, boolean backup) {
    return m_table.getEntry(key).getBoolean(backup);
  }

  /**
   * Returns the float at the given key. If this table does not have a value for that position, then
   * the given backup value will be returned.
   *
   * @param key the key
   * @param backup the value to return if none exists in the table
   * @return either the value in the table, or the backup
   */
  public static float getFloat(String key, float backup) {
    return (float) m_table.getEntry(key).getDouble(backup);
  }

  /**
   * Returns the long at the given key. If this table does not have a value for that position, then
   * the given backup value will be returned.
   *
   * @param key the key
   * @param backup the value to return if none exists in the table
   * @return either the value in the table, or the backup
   */
  public static long getLong(String key, long backup) {
    return m_table.getEntry(key).getInteger(backup);
  }
}
