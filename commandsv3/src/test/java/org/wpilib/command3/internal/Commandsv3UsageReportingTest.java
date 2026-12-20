// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.internal;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.PREFIX;

import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.wpilib.util.UsageReporting;

class Commandsv3UsageReportingTest {
  private record UsageReport(String key, String value) {}

  private final List<UsageReport> m_reports = new ArrayList<>();

  @BeforeEach
  void setUp() {
    Commandsv3UsageReporting.clear();
    UsageReporting.setReportUsageImpl((key, value) -> m_reports.add(new UsageReport(key, value)));
  }

  @AfterEach
  void tearDown() {
    UsageReporting.setReportUsageImpl(null);
    Commandsv3UsageReporting.clear();
  }

  @Test
  void reportCountableIncrementsReportedCount() {
    Commandsv3UsageReporting.reportCountable("TestCountable");
    Commandsv3UsageReporting.reportCountable("TestCountable");
    Commandsv3UsageReporting.reportCountable("TestCountable");

    assertEquals(
        List.of(
            new UsageReport(PREFIX + "/TestCountable", "1"),
            new UsageReport(PREFIX + "/TestCountable", "2"),
            new UsageReport(PREFIX + "/TestCountable", "3")),
        m_reports);
  }

  @Test
  void reportUsageAlwaysReportsEmptyString() {
    Commandsv3UsageReporting.reportUsage("TestUsage");
    Commandsv3UsageReporting.reportUsage("TestUsage");
    Commandsv3UsageReporting.reportUsage("TestUsage");

    assertEquals(List.of(new UsageReport(PREFIX + "/TestUsage", "")), m_reports);
  }
}
