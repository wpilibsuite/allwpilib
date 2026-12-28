// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.encode;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.list;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.map;

import java.util.Map;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.wpilib.backend.NetworkTablesTelemetryBackend;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.networktables.NetworkTablesJNI;
import org.wpilib.networktables.RawPublisher;
import org.wpilib.networktables.StructArraySubscriber;
import org.wpilib.simulation.SimHooks;
import org.wpilib.telemetry.Telemetry;
import org.wpilib.telemetry.TelemetryRegistry;

class LimelightNetworkTablesTest {
  private static final AtomicInteger CAMERA_NUMBER = new AtomicInteger();

  private final boolean m_wasPaused;

  LimelightNetworkTablesTest() {
    HAL.initialize();
    m_wasPaused = SimHooks.isTimingPaused();
  }

  @BeforeEach
  void setUp() {
    SimHooks.pauseTiming();
    TelemetryRegistry.reset();
    TelemetryRegistry.registerBackend(
        "", new NetworkTablesTelemetryBackend(NetworkTableInstance.getDefault(), "/Telemetry"));
  }

  @AfterEach
  void tearDown() {
    if (!m_wasPaused) {
      SimHooks.resumeTiming();
    }
    TelemetryRegistry.reset();
  }

  @Test
  void statusTracksFreshFramesAndDecodeErrors() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name);
        RawPublisher publisher = publisher(nt, name)) {
      assertEquals(Status.NO_DATA, limelight.getStatus());
      assertEquals(Status.NO_DATA, limelight.getLatestResults().status);
      assertFalse(limelight.getLatestResults().hasTarget());

      publisher.set(frame(1, true, 0.1), NetworkTablesJNI.now());
      nt.flushLocal();
      LimelightResults fresh = limelight.getLatestResults();
      assertAll(
          () -> assertEquals(Status.OK, limelight.getStatus()),
          () -> assertEquals(Status.OK, fresh.status),
          () -> assertTrue(fresh.hasTarget()),
          () -> assertTrue(limelight.isConnected()),
          () -> assertEquals(1, fresh.frameIndex));

      SimHooks.stepTiming(0.001);
      publisher.set(new byte[] {(byte) 0x81}, NetworkTablesJNI.now());
      nt.flushLocal();
      LimelightResults bad = limelight.getLatestResults();
      assertAll(
          () -> assertEquals(Status.DECODE_ERROR, limelight.getStatus()),
          () -> assertEquals(Status.DECODE_ERROR, bad.status),
          () -> assertFalse(bad.hasTarget()),
          () -> assertTrue(limelight.isConnected()));
    }
  }

  @Test
  void emptyPayloadClearsTargetAndCountsAsDecodeError() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable counts = nt.getTable("/Telemetry/limelight/" + name + "/counts");
    try (Limelight limelight = new Limelight(name);
        RawPublisher publisher = publisher(nt, name)) {
      long now = NetworkTablesJNI.now();
      publisher.set(frame(1, true, 0.1), now - 2_000);
      nt.flushLocal();
      assertTrue(limelight.getLatestResults().hasTarget());

      publisher.set(new byte[0], now - 1_000);
      nt.flushLocal();
      LimelightResults empty = limelight.getLatestResults();
      PoseEstimate[] estimates = limelight.readPoseEstimateQueue(PoseEstimateType.MT2_WPIBLUE);
      limelight.logTelemetry();
      nt.flushLocal();

      assertAll(
          () -> assertEquals(Status.DECODE_ERROR, empty.status),
          () -> assertFalse(empty.hasTarget()),
          () -> assertEquals(2, estimates.length),
          () -> assertTrue(estimates[0].isValid()),
          () -> assertFalse(estimates[1].isValid()),
          () ->
              assertNotEquals(
                  0, estimates[1].rejectionFlags & PoseEstimateConfig.REJECT_DECODE_ERROR),
          () -> assertEquals(1, counts.getEntry("DECODE_ERROR").getInteger(-1)));
    }
  }

  @Test
  void staleFrameMarksTheCameraUnhealthy() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name).withStaleFrameThreshold(0.01);
        RawPublisher publisher = publisher(nt, name)) {
      SimHooks.stepTiming(0.025);
      long staleTimestamp = NetworkTablesJNI.now();
      byte[] staleFrame = frame(2, true, 0.1);
      publisher.set(staleFrame, staleTimestamp);
      nt.flushLocal();
      SimHooks.stepTiming(0.025);
      PoseEstimate staleEstimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
      PoseEstimate[] accepted = limelight.readAcceptedPoseEstimates(PoseEstimateType.MT2_WPIBLUE);
      LimelightResults staleResults = limelight.getLatestResults();
      LimelightResults offlineResults = Limelight.decode(staleFrame, staleTimestamp);
      PoseEstimate offlineEstimate =
          limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, offlineResults);
      assertAll(
          () -> assertEquals(Status.STALE, limelight.getStatus()),
          () -> assertEquals(Status.STALE, staleResults.status),
          () -> assertFalse(staleResults.hasTarget()),
          () -> assertEquals(Status.OK, offlineResults.status),
          () -> assertTrue(offlineResults.hasTarget()),
          () -> assertFalse(limelight.isConnected()),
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
            new Limelight(infiniteName).withStaleFrameThreshold(Double.POSITIVE_INFINITY);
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
    try (Limelight limelight = new Limelight(name);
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
    try (Limelight limelight = new Limelight(name);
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
  void acceptedQueueSortsByCaptureTimestamp() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight limelight = new Limelight(name);
        RawPublisher publisher = publisher(nt, name)) {
      long now = NetworkTablesJNI.now();
      publisher.set(frame(22, true, 0.1, 5.0, 5.0), now - 20_000_000L);
      publisher.set(frame(23, true, 0.1, 45.0, 5.0), now);
      nt.flushLocal();

      PoseEstimate[] accepted = limelight.readAcceptedPoseEstimates(PoseEstimateType.MT2_WPIBLUE);

      assertAll(
          () -> assertEquals(2, accepted.length),
          () -> assertEquals(23, accepted[0].frameIndex),
          () -> assertEquals(22, accepted[1].frameIndex),
          () -> assertTrue(accepted[0].timestampSeconds < accepted[1].timestampSeconds));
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
      limelight.logTelemetry();
      nt.flushLocal();
      NetworkTable counts = nt.getTable("/Telemetry/limelight/" + name + "/counts");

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
      limelight.logTelemetry();
      nt.flushLocal();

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
    NetworkTable telemetry = nt.getTable("/Telemetry/limelight/" + name);
    NetworkTable poseTelemetry = telemetry.getSubTable("MT2_WPIBLUE");

    try (Limelight limelight = new Limelight(name)) {
      for (int i = 0; i < 3; i++) {
        PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
        limelight.logTelemetry();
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
    NetworkTable fieldTable = nt.getTable("/Telemetry/limelight/" + name + "/Field");
    try (Limelight limelight = new Limelight(name);
        StructArraySubscriber<Pose2d> fieldSub =
            fieldTable
                .getStructArrayTopic(name + "-MT2_WPIBLUE", Pose2d.struct)
                .subscribe(new Pose2d[0])) {
      LimelightResults results = Limelight.decode(frame(40, true, 0.1), 100_000_000L);

      PoseEstimate estimate = limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, results);
      limelight.logTelemetry();
      nt.flushLocal();

      Pose2d[] fieldPoses = fieldSub.get();
      assertAll(
          () -> assertEquals(Status.NO_DATA, limelight.getStatus()),
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals("Field2d", fieldTable.getEntry(".type").getString("")),
          () -> assertEquals(1, fieldPoses.length),
          () -> assertEquals(1.0, fieldPoses[0].getX(), 1e-9),
          () -> assertEquals(2.0, fieldPoses[0].getY(), 1e-9),
          () -> assertEquals(15.0, fieldPoses[0].getRotation().getDegrees(), 1e-9));
    }
  }

  @Test
  void telemetryPublishesCameraPoseInFieldSpace() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable poseTable = nt.getTable("/Telemetry/limelight/" + name + "/MT2_WPIBLUE");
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
      limelight.logTelemetry();
      nt.flushLocal();

      Pose3d[] published = cameraPoseSub.get();
      assertAll(
          () -> assertTrue(estimate.isValid()),
          () -> assertEquals(1, published.length),
          () -> assertEquals(1.0, published[0].getX(), 1e-9),
          () -> assertEquals(2.3, published[0].getY(), 1e-9),
          () -> assertEquals(0.5, published[0].getZ(), 1e-9),
          () -> assertEquals(Math.PI / 2.0, published[0].getRotation().getZ(), 1e-9));

      byte[] pitched =
          encode(
              map(
                  "v",
                  true,
                  "fidx",
                  51L,
                  "tl",
                  10.0,
                  "cl",
                  5.0,
                  "botpose_orb_wpiblue",
                  new double[] {1, 2, 0.4, 0, 30, 0},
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
      LimelightResults pitchedResults = Limelight.decode(pitched, 200_000_000L);
      PoseEstimate pitchedEstimate =
          limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE, pitchedResults);
      limelight.logTelemetry();
      nt.flushLocal();

      Pose3d[] pitchedPublished = cameraPoseSub.get();
      double pitchRad = Math.toRadians(30.0);
      assertAll(
          () -> assertTrue(pitchedEstimate.isValid()),
          () -> assertEquals(1, pitchedPublished.length),
          () ->
              assertEquals(
                  1.0 + 0.3 * Math.cos(pitchRad) + 0.5 * Math.sin(pitchRad),
                  pitchedPublished[0].getX(),
                  1e-9),
          () -> assertEquals(2.0, pitchedPublished[0].getY(), 1e-9),
          () ->
              assertEquals(
                  0.4 - 0.3 * Math.sin(pitchRad) + 0.5 * Math.cos(pitchRad),
                  pitchedPublished[0].getZ(),
                  1e-9),
          () -> assertEquals(pitchRad, pitchedPublished[0].getRotation().getY(), 1e-9));
    }
  }

  @Test
  void readsDoNotAutoLogAndLogTelemetryUsesConfiguredPath() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable defaultTable = nt.getTable("/Telemetry/limelight/" + name);
    NetworkTable customTable = nt.getTable("/Telemetry/vision/" + name);
    NetworkTable manualTable = nt.getTable("/Telemetry/manual/" + name);

    try (Limelight limelight = new Limelight(name).withTelemetryPath("vision/" + name);
        RawPublisher publisher = publisher(nt, name)) {
      assertThrows(NullPointerException.class, () -> limelight.withTelemetryPath(null));
      assertThrows(IllegalArgumentException.class, () -> limelight.withTelemetryPath(""));

      publisher.set(frame(1, true, 0.1), NetworkTablesJNI.now());
      nt.flushLocal();

      PoseEstimate[] estimates = limelight.readPoseEstimateQueue(PoseEstimateType.MT2_WPIBLUE);
      assertEquals(Status.OK, limelight.getStatus());
      nt.flushLocal();
      assertEquals(1, estimates.length);
      assertTrue(estimates[0].isValid());
      assertFalse(defaultTable.getTopic("status").exists());
      assertFalse(customTable.getTopic("status").exists());

      Telemetry.log("manual/" + name, limelight);
      nt.flushLocal();
      assertEquals("OK", manualTable.getEntry("status").getString(""));
      assertEquals(1, manualTable.getSubTable("counts").getEntry("accepted").getInteger(-1));

      limelight.logTelemetry();
      nt.flushLocal();
      assertEquals("OK", customTable.getEntry("status").getString(""));
      assertFalse(defaultTable.getTopic("status").exists());
    }
  }

  @Test
  void logTelemetryRefreshesHealthAndClearsStaleLivePoses() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable telemetryTable = nt.getTable("/Telemetry/limelight/" + name);
    NetworkTable poseTable = telemetryTable.getSubTable("MT2_WPIBLUE");

    try (Limelight limelight = new Limelight(name).withStaleFrameThreshold(1.0);
        RawPublisher publisher = publisher(nt, name);
        StructArraySubscriber<Pose2d> acceptedSub =
            poseTable.getStructArrayTopic("accepted", Pose2d.struct).subscribe(new Pose2d[0])) {
      publisher.set(frame(1, true, 0.1), NetworkTablesJNI.now());
      nt.flushLocal();

      limelight.logTelemetry();
      nt.flushLocal();
      assertEquals("OK", telemetryTable.getEntry("status").getString(""));
      assertTrue(telemetryTable.getEntry("connected").getBoolean(false));

      PoseEstimate[] estimates = limelight.readAcceptedPoseEstimates(PoseEstimateType.MT2_WPIBLUE);
      limelight.logTelemetry();
      nt.flushLocal();
      assertEquals(1, estimates.length);
      assertEquals(1, acceptedSub.get().length);

      limelight.withStaleFrameThreshold(0.01);
      SimHooks.stepTiming(0.025);
      limelight.logTelemetry();
      nt.flushLocal();
      assertEquals("STALE", telemetryTable.getEntry("status").getString(""));
      assertFalse(telemetryTable.getEntry("connected").getBoolean(true));
      assertEquals(0, acceptedSub.get().length);
    }
  }

  @Test
  void livePoseSlotsExpireIndependentlyAcrossPoseTypes() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable telemetryTable = nt.getTable("/Telemetry/limelight/" + name);
    NetworkTable mt1Table = telemetryTable.getSubTable("MT1_WPIBLUE");
    NetworkTable mt2Table = telemetryTable.getSubTable("MT2_WPIBLUE");

    try (Limelight limelight = new Limelight(name).withStaleFrameThreshold(1.0);
        RawPublisher publisher = publisher(nt, name);
        StructArraySubscriber<Pose2d> mt1Sub =
            mt1Table.getStructArrayTopic("accepted", Pose2d.struct).subscribe(new Pose2d[0]);
        StructArraySubscriber<Pose2d> mt2Sub =
            mt2Table.getStructArrayTopic("accepted", Pose2d.struct).subscribe(new Pose2d[0])) {
      long now = NetworkTablesJNI.now();
      publisher.set(frame(1, true, 0.1), now - 200_000_000L);
      nt.flushLocal();

      assertTrue(limelight.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE).isValid());
      limelight.logTelemetry();
      nt.flushLocal();
      assertEquals(1, mt1Sub.get().length);

      limelight.withStaleFrameThreshold(0.1);
      publisher.set(frame(2, true, 0.1), NetworkTablesJNI.now());
      nt.flushLocal();

      assertTrue(limelight.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE).isValid());
      limelight.logTelemetry();
      nt.flushLocal();
      assertEquals("OK", telemetryTable.getEntry("status").getString(""));
      assertEquals(0, mt1Sub.get().length);
      assertEquals(1, mt2Sub.get().length);
    }
  }

  private static RawPublisher publisher(NetworkTableInstance nt, String name) {
    return nt.getTable(name).getRawTopic("results_msgpack").publish("msgpack");
  }

  private static byte[] frame(long frameIndex, boolean fielded, double ambiguity) {
    return frame(frameIndex, fielded, ambiguity, 10.0, 5.0);
  }

  private static byte[] frame(
      long frameIndex,
      boolean fielded,
      double ambiguity,
      double targetingLatencyMs,
      double captureLatencyMs) {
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
            targetingLatencyMs,
            "cl",
            captureLatencyMs,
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
