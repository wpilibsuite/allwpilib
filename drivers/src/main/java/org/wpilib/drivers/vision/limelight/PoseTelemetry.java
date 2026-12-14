// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.datalog.DataLog;
import org.wpilib.datalog.StringLogEntry;
import org.wpilib.datalog.StructArrayLogEntry;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Quaternion;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.networktables.DoubleArrayPublisher;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.StringPublisher;
import org.wpilib.networktables.StructArrayPublisher;

final class PoseTelemetry {
  private final StructArrayPublisher<Pose2d> accepted;
  private final StructArrayPublisher<Pose2d> rejected;
  private final StructArrayPublisher<Pose3d> cameraPoseField;
  private final StringPublisher rejectionReasons;
  private final DoubleArrayPublisher fieldAccepted;
  private final DoubleArrayPublisher fieldRejected;

  private final StructArrayLogEntry<Pose2d> acceptedLog;
  private final StructArrayLogEntry<Pose2d> rejectedLog;
  private final StructArrayLogEntry<Pose3d> cameraPoseFieldLog;
  private final StringLogEntry rejectionReasonsLog;

  PoseTelemetry(
      NetworkTable telemetryTable,
      NetworkTable fieldTable,
      String cameraName,
      PoseEstimateType type) {
    String prefix = type.name() + "/";
    accepted = telemetryTable.getStructArrayTopic(prefix + "accepted", Pose2d.struct).publish();
    rejected = telemetryTable.getStructArrayTopic(prefix + "rejected", Pose2d.struct).publish();
    cameraPoseField =
        telemetryTable
            .getStructArrayTopic(prefix + "cameraPose_fieldspace", Pose3d.struct)
            .publish();
    rejectionReasons = telemetryTable.getStringTopic(prefix + "rejectionReasons").publish();
    fieldAccepted = fieldTable.getDoubleArrayTopic(cameraName + "-" + type.name()).publish();
    fieldRejected =
        fieldTable.getDoubleArrayTopic(cameraName + "-" + type.name() + "-rejected").publish();
    acceptedLog = null;
    rejectedLog = null;
    cameraPoseFieldLog = null;
    rejectionReasonsLog = null;
  }

  PoseTelemetry(DataLog log, String cameraName, PoseEstimateType type) {
    accepted = null;
    rejected = null;
    cameraPoseField = null;
    rejectionReasons = null;
    fieldAccepted = null;
    fieldRejected = null;
    String prefix = "/" + Limelight.TELEMETRY_TABLE + "/" + cameraName + "/" + type.name() + "/";
    acceptedLog = StructArrayLogEntry.create(log, prefix + "accepted", Pose2d.struct);
    rejectedLog = StructArrayLogEntry.create(log, prefix + "rejected", Pose2d.struct);
    cameraPoseFieldLog =
        StructArrayLogEntry.create(log, prefix + "cameraPose_fieldspace", Pose3d.struct);
    rejectionReasonsLog = new StringLogEntry(log, prefix + "rejectionReasons");
  }

  void publish(PoseEstimate estimate, Pose3d cameraPoseRobotSpace) {
    boolean drawRejected =
        estimate.fieldedTagCount > 0
            && estimate.rejectionFlags != 0
            && (estimate.rejectionFlags & PoseEstimateConfig.REJECT_MISSING_POSE) == 0
            && Double.isFinite(estimate.pose.getX())
            && Double.isFinite(estimate.pose.getY())
            && Double.isFinite(estimate.pose.getRotation().getRadians());
    Pose2d[] acceptedPoses = estimate.isValid() ? new Pose2d[] {estimate.pose} : new Pose2d[0];
    Pose2d[] rejectedPoses = drawRejected ? new Pose2d[] {estimate.pose} : new Pose2d[0];
    Pose3d[] cameraPoses = new Pose3d[0];
    if (estimate.isValid() && isFinitePose3d(cameraPoseRobotSpace)) {
      cameraPoses =
          new Pose3d[] {
            new Pose3d(estimate.pose)
                .transformBy(
                    new Transform3d(
                        cameraPoseRobotSpace.getTranslation(), cameraPoseRobotSpace.getRotation()))
          };
    }
    String reasons = PoseEstimateConfig.describeRejection(estimate.rejectionFlags);
    if (accepted != null) {
      accepted.set(acceptedPoses);
      cameraPoseField.set(cameraPoses);
      rejected.set(rejectedPoses);
      rejectionReasons.set(reasons);
      fieldAccepted.set(estimate.isValid() ? Limelight.fieldPose(estimate.pose) : new double[0]);
      fieldRejected.set(drawRejected ? Limelight.fieldPose(estimate.pose) : new double[0]);
    } else {
      acceptedLog.update(acceptedPoses);
      cameraPoseFieldLog.update(cameraPoses);
      rejectedLog.update(rejectedPoses);
      rejectionReasonsLog.update(reasons);
    }
  }

  private static boolean isFinitePose3d(Pose3d pose) {
    if (pose == null) {
      return false;
    }
    Quaternion q = pose.getRotation().getQuaternion();
    return Double.isFinite(pose.getX())
        && Double.isFinite(pose.getY())
        && Double.isFinite(pose.getZ())
        && Double.isFinite(q.getW())
        && Double.isFinite(q.getX())
        && Double.isFinite(q.getY())
        && Double.isFinite(q.getZ());
  }

  void clear() {
    if (accepted != null) {
      accepted.set(new Pose2d[0]);
      cameraPoseField.set(new Pose3d[0]);
      rejected.set(new Pose2d[0]);
      rejectionReasons.set("");
      fieldAccepted.set(new double[0]);
      fieldRejected.set(new double[0]);
    } else {
      acceptedLog.update(new Pose2d[0]);
      cameraPoseFieldLog.update(new Pose3d[0]);
      rejectedLog.update(new Pose2d[0]);
      rejectionReasonsLog.update("");
    }
  }

  void unpublish() {
    if (accepted != null) {
      accepted.close();
      cameraPoseField.close();
      rejected.close();
      rejectionReasons.close();
      fieldAccepted.close();
      fieldRejected.close();
    }
  }
}
