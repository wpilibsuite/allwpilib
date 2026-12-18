// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.internal;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.function.Function;
import org.wpilib.util.UsageReporting;

/**
 * Utility class for reporting usage statistics of the Command v3 framework. Functions in this class
 * are intended for internal use by the framework and should not be called directly by user code.
 */
public final class Commandsv3UsageReporting {
  private static final String PREFIX = "Commands v3";

  private static final Set<String> s_reportedUncountables = new HashSet<>();
  private static final Map<String, Counter> s_counters = new HashMap<>();
  private static final Map<String, String> s_keys = new HashMap<>();
  private static final Function<String, Counter> NEW_COUNTER = _ -> new Counter();
  private static final Function<String, String> MAKE_PREFIX = key -> PREFIX + "/" + key;

  // TODO: Make this a value class with Valhalla
  private static final class Counter {
    int m_count;

    int increment() {
      return ++m_count;
    }
  }

  private Commandsv3UsageReporting() {}

  /**
   * For internal use. Resets all caches of recorded keys and counters. Actual usage reporting data
   * is not cleared.
   */
  public static void clear() {
    s_reportedUncountables.clear();
    s_counters.clear();
    s_keys.clear();
  }

  /** For internal use. Reports usage of the Command v3 framework. */
  public static void reportFramework() {
    if (!s_reportedUncountables.contains(PREFIX)) {
      UsageReporting.reportUsage(PREFIX, "");
      s_reportedUncountables.add(PREFIX);
    }
  }

  /**
   * For internal use. Reports usage of a specific feature or component within the Command v3
   * framework.
   *
   * @param key The unique identifier for the feature or component.
   */
  public static void reportUsage(String key) {
    if (!s_reportedUncountables.contains(key)) {
      // Avoid string concatenation outside the condition to prevent unnecessary allocations
      UsageReporting.reportUsage(PREFIX + "/" + key, "");
      s_reportedUncountables.add(key);
    }
  }

  /**
   * For internal use. Reports countable usage of a specific feature or component within the Command
   * v3 framework.
   *
   * @param key The unique identifier for the feature or component.
   */
  public static void reportCountable(String key) {
    String reportingKey = s_keys.computeIfAbsent(key, MAKE_PREFIX);
    int count = s_counters.computeIfAbsent(key, NEW_COUNTER).increment();
    UsageReporting.reportUsage(reportingKey, Integer.toString(count));
  }
}
