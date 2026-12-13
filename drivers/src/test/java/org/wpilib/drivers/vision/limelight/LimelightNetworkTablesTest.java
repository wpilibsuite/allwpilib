// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.encode;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.list;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.map;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.wpilib.datalog.DataLogReader;
import org.wpilib.datalog.DataLogRecord;
import org.wpilib.datalog.DataLogWriter;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.networktables.NetworkTablesJNI;
import org.wpilib.networktables.RawPublisher;
import org.wpilib.networktables.StructArraySubscriber;
import org.wpilib.system.DataLogManager;

class LimelightNetworkTablesTest {
  private static final AtomicInteger CAMERA_NUMBER = new AtomicInteger();

  @Test
  void statusTracksFreshFramesAndDecodeErrors() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF);
        RawPublisher publisher = publisher(nt, name)) {
      assertEquals(Status.NO_DATA, limelight.getStatus());

      publisher.set(frame(1, true, 0.1), NetworkTablesJNI.now());
      nt.flushLocal();
      assertAll(
          () -> assertEquals(Status.OK, limelight.getStatus()),
          () -> assertTrue(limelight.isConnected()),
          () -> assertTrue(limelight.hasTarget()),
          () -> assertEquals(1, limelight.getLatestResults().frameIndex));

      publisher.set(new byte[] {(byte) 0x81}, NetworkTablesJNI.now());
      nt.flushLocal();
      assertAll(
          () -> assertEquals(Status.DECODE_ERROR, limelight.getStatus()),
          () -> assertTrue(limelight.isConnected()),
          () -> assertFalse(limelight.hasTarget()));
    }
  }

  @Test
  void staleFrameMarksTheCameraUnhealthy() throws InterruptedException {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight =
            new Limelight(name).withStaleFrameThreshold(0.01).withTelemetry(TelemetryMode.OFF);
        RawPublisher publisher = publisher(nt, name)) {
      Thread.sleep(25);
      long staleTimestamp = NetworkTablesJNI.now();
      byte[] staleFrame = frame(2, true, 0.1);
      publisher.set(staleFrame, staleTimestamp);
      nt.flushLocal();
      Thread.sleep(25);
      PoseEstimate staleEstimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
      PoseEstimate[] accepted = limelight.readAcceptedPoseEstimates(PoseEstimateType.MT2_WPIBLUE);
      PoseEstimate offlineEstimate =
          limelight.getPoseEstimate(
              PoseEstimateType.MT2_WPIBLUE, Limelight.decode(staleFrame, staleTimestamp));
      assertAll(
          () -> assertEquals(Status.STALE, limelight.getStatus()),
          () -> assertFalse(limelight.isConnected()),
          () -> assertFalse(limelight.hasTarget()),
          () -> assertFalse(staleEstimate.isValid()),
          () ->
              assertTrue(
                  (staleEstimate.rejectionFlags & PoseEstimateConfig.REJECT_STALE) != 0,
                  "expected REJECT_STALE flag"),
          () ->
              assertTrue(
                  PoseEstimateConfig.describeRejection(staleEstimate.rejectionFlags)
                      .contains("STALE")),
          () -> assertEquals(0, accepted.length),
          () -> assertTrue(offlineEstimate.isValid()));
    }
  }

  @Test
  void staleThresholdClampsInfinity() {
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    String infiniteName = cameraName();
    try (Limelight limelight =
            new Limelight(infiniteName)
                .withStaleFrameThreshold(Double.POSITIVE_INFINITY)
                .withTelemetry(TelemetryMode.OFF);
        RawPublisher publisher = publisher(nt, infiniteName)) {
      publisher.set(
          frame(3, true, 0.1), NetworkTablesJNI.now() - (long) Limelight.NT_TICKS_PER_SECOND);
      nt.flushLocal();
      assertEquals(Status.OK, limelight.getStatus());
    }
  }

  @Test
  void queueReturnsEveryFrameAndCachesTheNewest() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF);
        RawPublisher publisher = publisher(nt, name)) {
      long now = NetworkTablesJNI.now();
      publisher.set(frame(10, true, 0.1), now - 3_000);
      publisher.set(frame(11, true, 0.1), now - 2_000);
      publisher.set(frame(12, true, 0.1), now - 1_000);
      nt.flushLocal();

      LimelightResults[] frames = limelight.readResultsQueue();

      assertAll(
          () -> assertEquals(3, frames.length),
          () -> assertEquals(10, frames[0].frameIndex),
          () -> assertEquals(11, frames[1].frameIndex),
          () -> assertEquals(12, frames[2].frameIndex),
          () -> assertSame(frames[2], limelight.getLatestResults()),
          () -> assertEquals(0, limelight.readResultsQueue().length));
    }
  }

  @Test
  void acceptedQueueDropsRejectedFrames() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF);
        RawPublisher publisher = publisher(nt, name)) {
      long now = NetworkTablesJNI.now();
      publisher.set(frame(20, true, 0.1), now - 2_000);
      publisher.set(frame(21, false, 0.1), now - 1_000);
      nt.flushLocal();

      PoseEstimate[] accepted = limelight.readAcceptedPoseEstimates(PoseEstimateType.MT2_WPIBLUE);

      assertAll(
          () -> assertEquals(1, accepted.length),
          () -> assertEquals(20, accepted[0].frameIndex),
          () -> assertTrue(accepted[0].isValid()));
    }
  }

  @Test
  void countersAggregateAcrossPoseTypesAndRejectionReasons() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name);
        RawPublisher publisher = publisher(nt, name)) {
      long now = NetworkTablesJNI.now();
      publisher.set(frame(30, true, 0.1), now - 3_000);
      publisher.set(frame(31, true, 0.9), now - 2_000);
      publisher.set(frame(32, false, 0.1), now - 1_000);
      nt.flushLocal();

      PoseEstimate[] mt1 = limelight.readPoseEstimateQueue(PoseEstimateType.MT1_WPIBLUE);
      NetworkTable counts = nt.getTable(Limelight.TELEMETRY_TABLE + "/" + name + "/counts");

      assertAll(
          () -> assertEquals(3, mt1.length),
          () -> assertEquals(3, counts.getEntry("processed").getInteger(-1)),
          () -> assertEquals(1, counts.getEntry("accepted").getInteger(-1)),
          () -> assertEquals(2, counts.getEntry("rejected").getInteger(-1)),
          () -> assertEquals(1, counts.getEntry("AMBIGUITY").getInteger(-1)),
          () -> assertEquals(1, counts.getEntry("TAG_COUNT").getInteger(-1)),
          () -> assertEquals(1, counts.getEntry("NO_FIELDED_TAGS").getInteger(-1)));

      publisher.set(frame(33, true, 0.1), NetworkTablesJNI.now());
      nt.flushLocal();
      limelight.readPoseEstimateQueue(PoseEstimateType.MT2_WPIBLUE);

      assertAll(
          () -> assertEquals(4, counts.getEntry("processed").getInteger(-1)),
          () -> assertEquals(2, counts.getEntry("accepted").getInteger(-1)),
          () -> assertEquals(2, counts.getEntry("rejected").getInteger(-1)));
    }
  }

  @Test
  void neverConnectedCameraKeepsPoseRejectionReasonsBlank() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable telemetry = nt.getTable(Limelight.TELEMETRY_TABLE + "/" + name);
    NetworkTable poseTelemetry = telemetry.getSubTable("MT2_WPIBLUE");

    try (Limelight limelight = new Limelight(name)) {
      for (int i = 0; i < 3; i++) {
        PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
        nt.flushLocal();

        assertAll(
            () -> assertEquals(-1, estimate.frameIndex),
            () -> assertEquals("NO_DATA", telemetry.getEntry("status").getString("")),
            () -> assertEquals("", poseTelemetry.getEntry("rejectionReasons").getString("")));
      }
    }
  }

  @Test
  void explicitReplayPosePublishesWithoutLiveCameraData() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name)) {
      LimelightResults results = Limelight.decode(frame(40, true, 0.1), 100_000_000L);

      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);

      double[] fieldPose =
          nt.getTable(Limelight.TELEMETRY_TABLE + "/Field")
              .getEntry(name + "-MT2_WPIBLUE")
              .getDoubleArray(new double[0]);
      assertAll(
          () -> assertEquals(Status.NO_DATA, limelight.getStatus()),
          () -> assertTrue(estimate.isValid()),
          () -> assertArrayEquals(new double[] {1, 2, 15}, fieldPose, 1e-9));
    }
  }

  @Test
  void telemetryPublishesCameraPoseInFieldSpace() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable poseTable = nt.getTable(Limelight.TELEMETRY_TABLE + "/" + name + "/MT2_WPIBLUE");
    try (Limelight limelight = new Limelight(name);
        StructArraySubscriber<Pose3d> cameraPoseSub =
            poseTable
                .getStructArrayTopic("cameraPose_fieldspace", Pose3d.struct)
                .subscribe(new Pose3d[0])) {
      byte[] encoded =
          encode(
              map(
                  "v",
                  true,
                  "fidx",
                  50L,
                  "tl",
                  10.0,
                  "cl",
                  5.0,
                  "botpose_orb_wpiblue",
                  new double[] {1, 2, 0, 0, 0, 90},
                  "t6c_rs",
                  new double[] {0.3, 0.0, 0.5, 0, 0, 0},
                  "botpose_tagcount",
                  1L,
                  "botpose_avgdist",
                  2.0,
                  "botpose_avgarea",
                  1.0,
                  "Fiducial",
                  list(map("fID", 7L, "fielded", true, "ambig", 0.1))));
      LimelightResults results = Limelight.decode(encoded, 100_000_000L);
      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);
      nt.flushLocal();

      Pose3d[] published = cameraPoseSub.get();
      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals(1, published.length),
          () -> assertEquals(1.0, published[0].getX(), 1e-9),
          () -> assertEquals(2.3, published[0].getY(), 1e-9),
          () -> assertEquals(0.5, published[0].getZ(), 1e-9),
          () -> assertEquals(Math.PI / 2.0, published[0].getRotation().getZ(), 1e-9));
    }
  }

  @Test
  void logOnlyTelemetryWritesToDataLogWithoutPublishingOverNt(@TempDir Path tempDir)
      throws IOException {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable telemetry = nt.getTable(Limelight.TELEMETRY_TABLE + "/" + name);

    try (Limelight idleLogOnly =
        new Limelight(cameraName()).withTelemetry(TelemetryMode.LOG_ONLY)) {
      idleLogOnly.getStatus();
      assertTrue(DataLogManager.getLogDir().isEmpty());
    }

    Path logFile = tempDir.resolve("limelight.wpilog");
    try (DataLogWriter log = new DataLogWriter(logFile.toString());
        Limelight limelight = new Limelight(name).withTelemetry(log);
        RawPublisher publisher = publisher(nt, name)) {
      publisher.set(frame(1, true, 0.1));
      nt.flushLocal();

      PoseEstimate[] estimates = limelight.readPoseEstimateQueue(PoseEstimateType.MT2_WPIBLUE);
      nt.flushLocal();
      log.flush();

      assertEquals(1, estimates.length);
      assertTrue(estimates[0].isValid());
      assertFalse(telemetry.getTopic("status").exists());
      assertFalse(telemetry.getTopic("connected").exists());
      assertFalse(telemetry.getSubTable("MT2_WPIBLUE").getTopic("accepted").exists());
    }

    Set<String> entryNames = new HashSet<>();
    DataLogReader reader = new DataLogReader(ByteBuffer.wrap(Files.readAllBytes(logFile)));
    for (DataLogRecord record : reader) {
      if (record.isStart()) {
        entryNames.add(record.getStartData().name);
      }
    }
    String prefix = "/" + Limelight.TELEMETRY_TABLE + "/" + name + "/";
    assertAll(
        () -> assertTrue(entryNames.contains(prefix + "status")),
        () -> assertTrue(entryNames.contains(prefix + "connected")),
        () -> assertTrue(entryNames.contains(prefix + "MT2_WPIBLUE/accepted")),
        () -> assertTrue(entryNames.contains(prefix + "counts/accepted")));
  }

  private static RawPublisher publisher(NetworkTableInstance nt, String name) {
    return nt.getTable(name).getRawTopic("results_msgpack").publish("msgpack");
  }

  private static byte[] frame(long frameIndex, boolean fielded, double ambiguity) {
    Map<String, Object> fiducial =
        map(
            "fID", 7L,
            "fielded", fielded,
            "ambig", ambiguity);
    return encode(
        map(
            "v",
            true,
            "fidx",
            frameIndex,
            "tl",
            10.0,
            "cl",
            5.0,
            "botpose_wpiblue",
            new double[] {1, 2, 0, 0, 0, 15},
            "botpose_orb_wpiblue",
            new double[] {1, 2, 0, 0, 0, 15},
            "botpose_tagcount",
            1L,
            "botpose_avgdist",
            2.0,
            "botpose_avgarea",
            1.0,
            "Fiducial",
            list(fiducial)));
  }

  private static String cameraName() {
    return "nt-test-" + CAMERA_NUMBER.incrementAndGet();
  }
}
