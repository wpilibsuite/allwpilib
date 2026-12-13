// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.datalog.DataLog;
import org.wpilib.datalog.IntegerLogEntry;
import org.wpilib.networktables.IntegerPublisher;
import org.wpilib.networktables.NetworkTable;

final class PoseCountsTelemetry {
  private final IntegerPublisher processed;
  private final IntegerPublisher accepted;
  private final IntegerPublisher rejected;
  private final IntegerPublisher[] rejectionCounts;

  private final IntegerLogEntry processedLog;
  private final IntegerLogEntry acceptedLog;
  private final IntegerLogEntry rejectedLog;
  private final IntegerLogEntry[] rejectionCountsLog;

  private final long[] rejectionTotals = new long[Limelight.REJECTION_FLAGS.length];
  private long processedTotal;
  private long acceptedTotal;
  private long rejectedTotal;

  PoseCountsTelemetry(NetworkTable telemetryTable) {
    NetworkTable countsTable = telemetryTable.getSubTable("counts");
    processed = countsTable.getIntegerTopic("processed").publish();
    accepted = countsTable.getIntegerTopic("accepted").publish();
    rejected = countsTable.getIntegerTopic("rejected").publish();
    processed.set(0);
    accepted.set(0);
    rejected.set(0);
    rejectionCounts = new IntegerPublisher[Limelight.REJECTION_FLAGS.length];
    for (int i = 0; i < rejectionCounts.length; i++) {
      rejectionCounts[i] = countsTable.getIntegerTopic(Limelight.REJECTION_NAMES[i]).publish();
      rejectionCounts[i].set(0);
    }
    processedLog = null;
    acceptedLog = null;
    rejectedLog = null;
    rejectionCountsLog = null;
  }

  PoseCountsTelemetry(DataLog log, String cameraName) {
    processed = null;
    accepted = null;
    rejected = null;
    rejectionCounts = null;
    String prefix = "/" + Limelight.TELEMETRY_TABLE + "/" + cameraName + "/counts/";
    processedLog = new IntegerLogEntry(log, prefix + "processed");
    acceptedLog = new IntegerLogEntry(log, prefix + "accepted");
    rejectedLog = new IntegerLogEntry(log, prefix + "rejected");
    processedLog.update(0);
    acceptedLog.update(0);
    rejectedLog.update(0);
    rejectionCountsLog = new IntegerLogEntry[Limelight.REJECTION_FLAGS.length];
    for (int i = 0; i < rejectionCountsLog.length; i++) {
      rejectionCountsLog[i] = new IntegerLogEntry(log, prefix + Limelight.REJECTION_NAMES[i]);
      rejectionCountsLog[i].update(0);
    }
  }

  void count(PoseEstimate estimate) {
    if (processed != null) {
      processed.set(++processedTotal);
      if (estimate.isValid()) {
        accepted.set(++acceptedTotal);
        return;
      }
      rejected.set(++rejectedTotal);
      for (int i = 0; i < Limelight.REJECTION_FLAGS.length; i++) {
        if ((estimate.rejectionFlags & Limelight.REJECTION_FLAGS[i]) != 0) {
          rejectionCounts[i].set(++rejectionTotals[i]);
        }
      }
    } else {
      processedLog.update(++processedTotal);
      if (estimate.isValid()) {
        acceptedLog.update(++acceptedTotal);
        return;
      }
      rejectedLog.update(++rejectedTotal);
      for (int i = 0; i < Limelight.REJECTION_FLAGS.length; i++) {
        if ((estimate.rejectionFlags & Limelight.REJECTION_FLAGS[i]) != 0) {
          rejectionCountsLog[i].update(++rejectionTotals[i]);
        }
      }
    }
  }

  void unpublish() {
    if (processed != null) {
      processed.close();
      accepted.close();
      rejected.close();
      for (IntegerPublisher rejectionCount : rejectionCounts) {
        rejectionCount.close();
      }
    }
  }
}
