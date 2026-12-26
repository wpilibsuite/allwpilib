// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.wpilib.backend.NetworkTablesTelemetryBackend;
import org.wpilib.drivers.vision.limelight.FieldMap;
import org.wpilib.drivers.vision.limelight.IMUMode;
import org.wpilib.drivers.vision.limelight.Limelight;
import org.wpilib.drivers.vision.limelight.LimelightResults;
import org.wpilib.drivers.vision.limelight.PipelineConfiguration;
import org.wpilib.drivers.vision.limelight.PoseEstimate;
import org.wpilib.drivers.vision.limelight.PoseEstimateType;
import org.wpilib.drivers.vision.limelight.SharedMapState;
import org.wpilib.drivers.vision.limelight.Status;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.simulation.SimHooks;
import org.wpilib.telemetry.TelemetryRegistry;

class LimelightSimTest {
  private static final double EPSILON = 1e-6;
  private static final AtomicInteger CAMERA_NUMBER = new AtomicInteger();

  // A 16 x 8 m field. Tag 1 sits 2 m ahead of field center at 0.5 m height, facing the center.
  // Tag 2 sits 3 m behind the center facing away, so a camera at the center never sees it.
  private static final String FIELD_MAP =
      """
      {"fiducials":[
        {"family":"apriltag3_36h11_classic","id":1,"size":165.1,
         "transform":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],"unique":true},
        {"family":"apriltag3_36h11_classic","id":2,"size":165.1,
         "transform":[1,0,0,-3, 0,1,0,0, 0,0,1,0.5, 0,0,0,1],"unique":true}],
       "type":"frc","fieldlength":16.0,"fieldwidth":8.0}
      """;

  private static final Pose2d ROBOT_AT_CENTER = new Pose2d(8.0, 4.0, new Rotation2d());
  private static final Pose3d CAMERA_POSE = new Pose3d(0, 0, 0.5, new Rotation3d());

  @BeforeAll
  static void initializeHal() {
    assertTrue(HAL.initialize());
  }

  @BeforeEach
  void pauseSimClock() {
    SimHooks.pauseTiming();
    SimHooks.stepTiming(0.1);
  }

  @AfterEach
  void resumeSimClock() {
    SimHooks.resumeTiming();
  }

  @Test
  void simulatedFramesDecodeThroughTheLibrary() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withCaptureLatencyMillis(5, 5)
                .withTargetingLatencyMillis(15, 15)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      Limelight.setSharedRobotOrientation(30);
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();

      LimelightResults results = camera.getLatestResults();
      PoseEstimate mt1 = camera.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE);
      PoseEstimate mt2 = camera.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);

      assertAll(
          () -> assertEquals(Status.OK, camera.getStatus()),
          () -> assertTrue(results.hasTarget()),
          () -> assertTrue(results.error.isEmpty(), results.error),
          () -> assertArrayEquals(new int[] {1}, sim.getVisibleTagIds()),
          () -> assertEquals(1, results.fiducialTargets.length),
          () -> assertEquals(1, results.fiducialTargets[0].fiducialId),
          () -> assertTrue(results.fiducialTargets[0].fielded),
          () -> assertEquals(0.0, results.txDegrees, 1e-9),
          () -> assertEquals(0.0, results.tyDegrees, 1e-9),
          () -> assertEquals(2.0, results.targetDistanceMeters, EPSILON),
          () -> assertEquals(5.0, results.captureLatencyMillis, EPSILON),
          () -> assertEquals(15.0, results.targetingLatencyMillis, EPSILON),
          () -> assertEquals("pipe_fiducial", results.pipelineType),
          () -> assertEquals(LimelightHardware.LIMELIGHT_4.getHardwareType(), results.hardwareType),
          () -> assertFalse(results.intrinsics.customCalibration),
          () -> assertEquals(1280.0, results.intrinsics.resolutionWidthPixels, EPSILON));

      assertAll(
          () -> assertTrue(mt1.isValid(), () -> "MT1 " + mt1),
          () -> assertEquals(8.0, mt1.pose.getX(), EPSILON),
          () -> assertEquals(4.0, mt1.pose.getY(), EPSILON),
          () -> assertEquals(0.0, mt1.pose.getRotation().getDegrees(), EPSILON),
          () -> assertEquals(1, mt1.fieldedTagCount),
          () -> assertEquals(2.0, mt1.avgTagDistanceMeters, EPSILON),
          () -> assertTrue(mt2.isValid(), () -> "MT2 " + mt2),
          // The published yaw is 30 degrees off truth, so MegaTag2 swings around the tag at
          // (10, 4): the 2 m tag vector turned by 30 degrees puts the robot at (8.27, 3.0).
          () -> assertEquals(10 - 2 * Math.cos(Math.toRadians(30)), mt2.pose.getX(), EPSILON),
          () -> assertEquals(4 - 2 * Math.sin(Math.toRadians(30)), mt2.pose.getY(), EPSILON),
          () -> assertEquals(30.0, mt2.pose.getRotation().getDegrees(), EPSILON),
          () -> assertEquals(results.receiveTimestampSeconds - 0.020, mt2.timestampSeconds, 1e-9));
    } finally {
      Limelight.setSharedRobotOrientation(0);
    }
  }

  @Test
  void simHooksTimingControlsFrameRateAndStaleness() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(1, camera.readResultsQueue().length);
      assertEquals(Status.OK, camera.getStatus());

      // LIMELIGHT_4 runs at 120 Hz (8.33 ms period); 4 ms is too early for a second frame.
      SimHooks.stepTiming(0.004);
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(0, camera.readResultsQueue().length);

      // Stepping another 5 ms crosses the 8.33 ms period and emits a fresh frame.
      SimHooks.stepTiming(0.005);
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(1, camera.readResultsQueue().length);

      // Advancing past STALE_FRAME_SECONDS without publishing makes Limelight report STALE.
      SimHooks.stepTiming(0.300);
      assertEquals(Status.STALE, camera.getStatus());
    }
  }

  @Test
  void redOriginMirrorsTheBluePose() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();

      PoseEstimate red = camera.getPoseEstimate(PoseEstimateType.MT1_WPIRED);
      assertAll(
          () -> assertTrue(red.isValid()),
          () -> assertEquals(8.0, red.pose.getX(), EPSILON),
          () -> assertEquals(4.0, red.pose.getY(), EPSILON),
          () -> assertEquals(180.0, Math.abs(red.pose.getRotation().getDegrees()), EPSILON));
    }
  }

  @Test
  void nonAprilTagPipelinePublishesEmptyFramesWithoutWarning() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_3G)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)
                .withPipeline(
                    3,
                    PipelineConfiguration.fromString(
                        "{\"pipeline_type\":\"pipe_neuraldetector\"}"))) {
      camera.setPipelineIndex(3);
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();

      LimelightResults results = camera.getLatestResults();
      PoseEstimate estimate = camera.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
      assertAll(
          () -> assertEquals(Status.OK, camera.getStatus()),
          () -> assertFalse(results.hasTarget()),
          () -> assertEquals("pipe_neuraldetector", results.pipelineType),
          () -> assertEquals(3, results.pipelineIndex),
          () -> assertEquals(0, results.fiducialTargets.length),
          () -> assertEquals(new Pose3d(), results.getRobotPose(PoseEstimateType.MT2_WPIBLUE)),
          () -> assertFalse(estimate.isValid()));
    }
  }

  @Test
  void idFilterOverrideAndCropHideTags() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      camera.setFiducialIdFiltersOverride(new int[] {2});
      sim.update(ROBOT_AT_CENTER);
      assertEquals(0, sim.getVisibleTagIds().length);

      camera.clearFiducialIdFiltersOverride();
      // A crop window that excludes the image center hides the tag straight ahead.
      camera.setCropWindowOverride(0.5, 1.0, -1.0, 1.0);
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertEquals(0, sim.getVisibleTagIds().length);

      camera.clearCropWindowOverride();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertArrayEquals(new int[] {1}, sim.getVisibleTagIds());
    }
  }

  @Test
  void codePipelineOverrideBeatsTheIndexMapping() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      camera.setPipelineConfigurationOverride(
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"fiducial_idfilters\":[2]}"));
      camera.setUsePipelineConfigurationOverride(true);
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();

      LimelightResults results = camera.getLatestResults();
      assertAll(
          () -> assertEquals(0, sim.getVisibleTagIds().length),
          () -> assertTrue(results.pipelineConfigurationOverrideActive));

      camera.setUsePipelineConfigurationOverride(false);
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertArrayEquals(new int[] {1}, sim.getVisibleTagIds());
    }
  }

  @Test
  void sharedMapFromNetworkTablesFeedsTheSim() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withCameraPose(CAMERA_POSE)) {
      Limelight.setSharedMap(FieldMap.fromString(FIELD_MAP));
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();
      assertArrayEquals(new int[] {1}, sim.getVisibleTagIds());
      assertTrue(camera.getLatestResults().sharedMapActive);
    } finally {
      Limelight.clearSharedMap();
    }
  }

  @Test
  void throttleLowersTheFrameRate() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      camera.setThrottle(1000);
      for (int i = 0; i < 5; i++) {
        sim.update(ROBOT_AT_CENTER);
        stepFrame();
      }
      NetworkTableInstance.getDefault().flushLocal();
      assertEquals(1, camera.readResultsQueue().length);
    }
  }

  @Test
  void disconnectionsStopFramesUntilReconnect() {
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();
      assertEquals(1, camera.readResultsQueue().length);

      // Deterministic disconnect stops frames until reconnected.
      sim.setConnected(false);
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();
      assertEquals(0, camera.readResultsQueue().length);

      sim.setConnected(true);
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();
      assertEquals(1, camera.readResultsQueue().length);

      // A disconnection every frame that lasts 10 s: nothing arrives over 5 x 20 ms steps.
      sim.withDisconnections(1e12, 10.0);
      for (int i = 0; i < 5; i++) {
        stepFrame();
        sim.update(ROBOT_AT_CENTER);
      }
      NetworkTableInstance.getDefault().flushLocal();
      assertEquals(0, camera.readResultsQueue().length);

      // Reconnecting clears any active random disconnect timer.
      sim.withDisconnections(0, 0);
      sim.setConnected(true);
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();
      assertEquals(1, camera.readResultsQueue().length);
    }
  }

  @Test
  void parsersRejectMalformedFilesGracefully() {
    assertEquals("pipe_unknown", SimPipeline.parse("not json").type);
    assertEquals("pipe_color", SimPipeline.parse("{}").type);
    SimFieldMap map = SimFieldMap.parse(FIELD_MAP);
    assertAll(
        () -> assertEquals(2, map.tags.size()),
        () -> assertEquals(16.0, map.fieldLengthMeters, EPSILON),
        () -> assertEquals(0.1651, map.tags.get(0).sizeMeters(), EPSILON),
        () -> assertEquals(2.0, map.tags.get(0).poseFieldCenter().getX(), EPSILON),
        () ->
            assertEquals(
                180.0,
                Math.abs(Math.toDegrees(map.tags.get(0).poseFieldCenter().getRotation().getZ())),
                EPSILON));
  }

  @Test
  void tagWithACornerBehindTheCameraIsSkippedNotCrashed() {
    // Tag 5 sits 6 cm in front of the lens, turned 120 degrees, so its near corners are behind
    // the image plane while its center is in front and it still faces the camera.
    String map =
        FIELD_MAP.replace(
            "\"unique\":true}],",
            "\"unique\":true},{\"family\":\"apriltag3_36h11_classic\",\"id\":5,\"size\":165.1,"
                + "\"transform\":[-0.5,-0.8660254,0,0.06, 0.8660254,-0.5,0,0, 0,0,1,0.5, 0,0,0,1],"
                + "\"unique\":true}],");
    assertEquals(3, SimFieldMap.parse(map).tags.size(), "tag 5 must be in the map");
    try (LimelightSim sim =
        new LimelightSim(cameraName(), LimelightHardware.LIMELIGHT_4)
            .withSeed(1)
            .withFieldMap(FieldMap.fromString(map))
            .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      int[] ids = sim.getVisibleTagIds();
      assertAll(
          () -> assertEquals(1, ids.length, "only tag 1 is visible"),
          () -> assertEquals(1, ids[0]));
    }
  }

  @Test
  void cropOverrideFollowsTheFirmwareRulesAndKeystoneCutsTheCorners() {
    // Tag 1 is 2 m ahead. The camera yaws left 35 degrees so the tag lands near the right edge, and
    // the tag is raised so it sits well above center.
    String raisedTag =
        FIELD_MAP.replace(
            "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1]",
            "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.9, 0,0,0,1]");
    Pose3d yawedLeft = new Pose3d(0, 0, 0.5, new Rotation3d(0, 0, Math.toRadians(35)));
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(raisedTag))
                .withCameraPose(yawedLeft)) {
      sim.update(ROBOT_AT_CENTER);
      assertEquals(1, sim.getVisibleTagIds().length, "seen with no crop");

      // An all-zero override means no override.
      nt.getTable(name).getEntry("crop").setDoubleArray(new double[4]);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertEquals(1, sim.getVisibleTagIds().length, "zeros do not crop");

      // A reversed pair still means the left half, which excludes a tag on the right.
      camera.setCropWindowOverride(0, -1, -1, 1);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertEquals(0, sim.getVisibleTagIds().length, "left half only");
      camera.clearCropWindowOverride();
      nt.flushLocal();

      // Keystone from code: shrink the right edge hard. The raised tag near the right edge falls
      // outside the trapezoid.
      camera.setKeystoneOverride(0.95, 0);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertEquals(0, sim.getVisibleTagIds().length, "keystone cuts the right edge");

      // Shrinking the left edge instead leaves the tag alone.
      camera.setKeystoneOverride(-0.95, 0);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertEquals(1, sim.getVisibleTagIds().length, "keystone on the far side");
    }
  }

  @Test
  void crosshairShiftsTxAndTyButNotTheNoCrosshairValues() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    SimCamera cameraModel = new SimCamera(LimelightHardware.LIMELIGHT_4);
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      // Single crosshair moved half way to the right and a quarter up.
      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"cross_a_x\":0.5,\"cross_a_y\":0.25}"));
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults single = camera.getLatestResults();
      double[] pixel = cameraModel.normalizedToPixel(0.5, 0.25);
      double[] centerPixel = cameraModel.normalizedToPixel(0, 0);
      double[] atCross = cameraModel.pixelToDegrees(pixel[0], pixel[1]);
      double[] atCenter = cameraModel.pixelToDegrees(centerPixel[0], centerPixel[1]);
      double[] cross = {atCross[0] - atCenter[0], atCross[1] - atCenter[1]};
      assertAll(
          () -> assertTrue(cross[0] > 15, "crosshair is well to the right: " + cross[0]),
          () -> assertTrue(cross[1] > 5, "crosshair is above center: " + cross[1]),
          () -> assertEquals(0.0, single.txDegreesNoCrosshair, 1e-6),
          () -> assertEquals(-cross[0], single.txDegrees, 1e-6),
          () -> assertEquals(single.tyDegreesNoCrosshair - cross[1], single.tyDegrees, 1e-6));

      // Dual mode: the crosshair moves from A (area 1) to B (area 0) with the target's area, so it
      // lands a little short of B for this tag.
      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"calibration_type\":1,"
                  + "\"cross_a_x\":0.5,\"cross_a_a\":1.0,\"cross_b_x\":-0.5,\"cross_b_a\":0.0}"));
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults dual = camera.getLatestResults();
      double fraction = 1.0 - dual.targetAreaPercent / 100.0;
      double[] pixelDual = cameraModel.normalizedToPixel(0.5 + fraction * (-0.5 - 0.5), 0);
      double crossDual = cameraModel.pixelToDegrees(pixelDual[0], pixelDual[1])[0] - atCenter[0];
      assertAll(
          () -> assertTrue(fraction > 0.99 && fraction < 1.0, "fraction " + fraction),
          () -> assertEquals(-crossDual, dual.txDegrees, 1e-6));
    }
  }

  @Test
  void cornersRideAlongOnlyWhenThePipelineSendsThem() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(0, camera.getLatestResults().fiducialTargets[0].corners.length);

      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"send_corners\":1}"));
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      double[][] corners = camera.getLatestResults().fiducialTargets[0].corners;
      assertEquals(4, corners.length);
    }
  }

  @Test
  void presetWithoutAnImuReportsZeroYawAndItsOwnResolution() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    String withDrawing =
        FIELD_MAP.replace("\"type\":\"frc\",", "\"type\":\"frc\",\"pngBase64\":\"abc\",");
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_3A)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(withDrawing))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(10)));
      nt.flushLocal();
      LimelightResults results = camera.getLatestResults();
      assertAll(
          () -> assertArrayEquals(new int[] {1}, sim.getVisibleTagIds()),
          () -> assertEquals(0.0, results.imu.yawDegrees, EPSILON),
          () -> assertEquals(960.0, results.intrinsics.resolutionHeightPixels, EPSILON));
    }
  }

  @Test
  void visualizationPublishesTheMapAndTheIds() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    TelemetryRegistry.reset();
    TelemetryRegistry.registerBackend("", new NetworkTablesTelemetryBackend(nt, "/Telemetry"));
    NetworkTable viz = nt.getTable("/Telemetry/limelight_sim/" + name);
    try (LimelightSim sim =
        new LimelightSim(name, LimelightHardware.LIMELIGHT_4)
            .withSeed(1)
            .withPixelNoise(0)
            .withFieldMap(FieldMap.fromString(FIELD_MAP))
            .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertFalse(viz.getTopic("visibleTagIds").exists(), "update() has no telemetry side effect");

      sim.logTelemetry();
      nt.flushLocal();
      Pose3d[] mapTags;
      try (var sub = viz.getStructArrayTopic("mapTags", Pose3d.struct).subscribe(new Pose3d[0])) {
        mapTags = sub.get();
      }
      final long[] mapIds = viz.getEntry("mapTagIds").getIntegerArray(new long[0]);
      final long[] visibleIds = viz.getEntry("visibleTagIds").getIntegerArray(new long[0]);

      String customPath = "sim_custom/" + name;
      sim.withTelemetryPath(customPath);
      sim.logTelemetry();
      nt.flushLocal();
      long[] customVisible =
          nt.getTable("/Telemetry/" + customPath)
              .getEntry("visibleTagIds")
              .getIntegerArray(new long[0]);

      assertAll(
          () -> assertEquals(2, mapTags.length),
          () -> assertArrayEquals(new long[] {1, 2}, mapIds),
          () -> assertEquals(10.0, mapTags[0].getX(), 1e-6, "tag 1 in blue origin"),
          () -> assertEquals(4.0, mapTags[0].getY(), 1e-6),
          () -> assertArrayEquals(new long[] {1}, visibleIds, "only tag 1 faces the camera"),
          () -> assertArrayEquals(new long[] {1}, customVisible),
          () -> assertThrows(NullPointerException.class, () -> sim.withTelemetryPath(null)),
          () -> assertThrows(IllegalArgumentException.class, () -> sim.withTelemetryPath("")));
    } finally {
      TelemetryRegistry.reset();
    }
  }

  @Test
  void libraryTelemetryPlacesTheCameraOnTheField() {
    // Two tags so the estimate is accepted. The camera is 0.5 m above the robot center at (8, 4).
    String twoTags =
        FIELD_MAP.replace(
            "\"unique\":true}],",
            "\"unique\":true},{\"family\":\"apriltag3_36h11_classic\",\"id\":3,\"size\":165.1,"
                + "\"transform\":[-1,0,0,4, 0,-1,0,0.5, 0,0,1,0.5, 0,0,0,1],\"unique\":true}],");
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    TelemetryRegistry.reset();
    TelemetryRegistry.registerBackend("", new NetworkTablesTelemetryBackend(nt, "/Telemetry"));
    NetworkTable telemetry = nt.getTable("/Telemetry/limelight/" + name);
    try (Limelight camera = new Limelight(name, CAMERA_POSE);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(twoTags))) {
      nt.flushLocal();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      PoseEstimate estimate = camera.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE);
      camera.logTelemetry();
      nt.flushLocal();
      assertTrue(estimate.isValid(), "estimate accepted");
      Pose3d[] cameraField;
      try (var sub =
          telemetry
              .getSubTable(PoseEstimateType.MT1_WPIBLUE.name())
              .getStructArrayTopic("cameraPose_fieldspace", Pose3d.struct)
              .subscribe(new Pose3d[0])) {
        cameraField = sub.get();
      }
      assertAll(
          () -> assertEquals(1, cameraField.length),
          () -> assertEquals(8.0, cameraField[0].getX(), 1e-6),
          () -> assertEquals(4.0, cameraField[0].getY(), 1e-6),
          () -> assertEquals(0.5, cameraField[0].getZ(), 1e-6));
    } finally {
      TelemetryRegistry.reset();
    }
  }

  @Test
  void basicTargetingKeysPublishBesideEnvelope() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    NetworkTable table = nt.getTable(name);
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertAll(
          () -> assertTrue(table.getEntry("tx").exists()),
          () -> assertTrue(table.getEntry("ty").exists()),
          () -> assertEquals(0, table.getEntry("getcodepipeline_enabled").getInteger(-1)),
          () -> assertTrue(table.getEntry("payloads").getDoubleArray(new double[0])[1] > 100),
          () -> assertFalse(table.getEntry("tv").exists()),
          () -> assertFalse(table.getEntry("botpose_wpiblue").exists()));
    }
  }

  @Test
  void sortModeAndPriorityIdChooseThePrimaryTarget() {
    // Tag 1 is 2 m ahead and large. Tag 3 is 4 m ahead, 0.5 m to the left, and small.
    String twoTags =
        FIELD_MAP.replace(
            "\"unique\":true}],",
            "\"unique\":true},{\"family\":\"apriltag3_36h11_classic\",\"id\":3,\"size\":165.1,"
                + "\"transform\":[-1,0,0,4, 0,-1,0,0.5, 0,0,1,0.5, 0,0,0,1],\"unique\":true}],");
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(twoTags))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults largest = camera.getLatestResults();
      assertAll(
          () -> assertEquals(2, largest.fiducialTargets.length),
          () -> assertEquals(1, largest.fiducialTargets[0].fiducialId, "largest first by default"),
          () -> assertEquals(0.0, largest.txDegrees, 1e-6));

      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"contour_sort_final\":1}"));
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults smallest = camera.getLatestResults();
      assertAll(
          () -> assertEquals(3, smallest.fiducialTargets[0].fiducialId, "smallest first"),
          () -> assertEquals(-Math.toDegrees(Math.atan2(0.5, 4.0)), smallest.txDegrees, 1e-6),
          () -> assertEquals(Math.hypot(4.0, 0.5), smallest.targetDistanceMeters, 1e-6));

      // Leftmost in the image is tag 3 too. Rightmost is tag 1.
      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"contour_sort_final\":4}"));
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(1, camera.getLatestResults().fiducialTargets[0].fiducialId, "rightmost");

      // A priority ID from robot code beats the sort mode.
      camera.setPriorityTagIdOverride(3);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(3, camera.getLatestResults().fiducialTargets[0].fiducialId, "priority id");
    }
  }

  @Test
  void pointOfInterestFollowsThePipelineThenTheOverrideThenTheMap() {
    // Tag 1 faces the camera 2 m ahead. A point of interest 0.5 m to the tag's left is 0.5 m to
    // the camera's right, so tx turns positive and tdist grows.
    String mapWithPoi =
        FIELD_MAP.replace(
            "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],\"unique\":true}",
            "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],\"unique\":true,"
                + "\"poi\":[0,0.5,0]}");
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(mapWithPoi))
                .withCameraPose(CAMERA_POSE)) {
      // No source: the tag center.
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults center = camera.getLatestResults();
      assertAll(
          () -> assertEquals(0.0, center.txDegrees, 1e-6),
          () -> assertEquals(2.0, center.targetDistanceMeters, 1e-6));

      // Map point, enabled by the pipeline.
      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"use_fmap_poi\":1}"));
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults fromMap = camera.getLatestResults();
      assertAll(
          () -> assertEquals(Math.toDegrees(Math.atan2(0.5, 2.0)), fromMap.txDegrees, 1e-6),
          () -> assertEquals(Math.hypot(2.0, 0.5), fromMap.targetDistanceMeters, 1e-6));

      // Robot code override wins over the map.
      camera.setFiducial3DOffsetOverride(0, -0.5, 0);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(
          -Math.toDegrees(Math.atan2(0.5, 2.0)), camera.getLatestResults().txDegrees, 1e-6);

      // The pipeline's own point wins over everything.
      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"tsf\":0,\"tss\":0,\"tsu\":0.25}"));
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults fromPipeline = camera.getLatestResults();
      assertAll(
          () -> assertEquals(0.0, fromPipeline.txDegrees, 1e-6),
          () -> assertEquals(Math.toDegrees(Math.atan2(0.25, 2.0)), fromPipeline.tyDegrees, 1e-6));
    }
  }

  @Test
  void anAmbiguousTagSometimesReportsTheMirroredPose() {
    // A small tag far away with heavy pixel noise is ambiguous. Over many frames some per-tag
    // poses come out mirrored: the tag's left side lands on the camera's other side.
    String farTag =
        """
        {"fiducials":[
          {"family":"apriltag3_36h11_classic","id":1,"size":165.1,
           "transform":[-0.984807753,0.173648178,0,6, -0.173648178,-0.984807753,0,0.6,
                        0,0,1,0.5, 0,0,0,1],
           "unique":true}],
         "type":"frc","fieldlength":16.0,"fieldwidth":8.0}
        """;
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    int flipped = 0;
    int frames = 0;
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(5)
                .withPixelNoise(3.0)
                .withFieldMap(FieldMap.fromString(farTag))
                .withCameraPose(CAMERA_POSE)) {
      for (int i = 0; i < 200; i++) {
        stepFrame();
        sim.update(ROBOT_AT_CENTER);
        nt.flushLocal();
        LimelightResults results = camera.getLatestResults();
        if (results.fiducialTargets.length != 1) {
          continue;
        }
        frames++;
        // The true tag yaw in camera space is about 170 degrees. The mirrored solution is about
        // -170 degrees, on the other side of 180. Compare through the sine of the yaw.
        double yaw = results.fiducialTargets[0].targetPoseCameraSpace.getRotation().getZ();
        if (Math.sin(yaw) < 0) {
          flipped++;
        }
      }
    }
    assertTrue(frames > 150, "frames " + frames);
    assertTrue(flipped > 0 && flipped < frames, "flipped " + flipped + " of " + frames);
  }

  @Test
  void hardwarePresetsAreCenteredAndSymmetric() {
    LimelightHardware[] presets = {
      LimelightHardware.LIMELIGHT_3,
      LimelightHardware.LIMELIGHT_3A,
      LimelightHardware.LIMELIGHT_3G,
      LimelightHardware.LIMELIGHT_4,
      LimelightHardware.LIMELIGHT_2_PLUS,
      LimelightHardware.ARDUCAM_OV9281_USB,
      LimelightHardware.ARDUCAM_OV9782_GOBILDA_GLOBAL,
      LimelightHardware.ARDUCAM_OV2311_USB,
      LimelightHardware.INNOMAKER_OV9281_USB,
      LimelightHardware.LOGITECH_C930,
      LimelightHardware.LOGITECH_C270_720P_MODEL_B,
      LimelightHardware.LOGITECH_C270_960P_MODEL_A,
      LimelightHardware.LOGI_C270_HD_720P_MODEL_C,
      LimelightHardware.LOGITECH_C310,
      LimelightHardware.LOGITECH_C920,
      LimelightHardware.LOGITECH_BRIO_101,
      LimelightHardware.LOGITECH_BRIO_100,
      LimelightHardware.NEXIGO_N60_FHD,
      LimelightHardware.LOGITECH_C922_PRO_STREAM,
      LimelightHardware.LOGITECH_1080P_PRO_STREAM,
      LimelightHardware.WAVESHARE_OV9281_USB,
      LimelightHardware.UC60_GOBILDA_ROLLING,
      LimelightHardware.THRIFTYBOT_THRIFTYCAM,
      LimelightHardware.THRIFTYBOT_THRIFTIESTCAM,
      LimelightHardware.MICROSOFT_LIFECAM_HD_3000,
      LimelightHardware.SONY_PS3_EYE,
    };
    for (LimelightHardware hw : presets) {
      double[] k = hw.getCameraMatrix();
      double[] d = hw.getDistortion();
      assertAll(
          hw.getLabel(),
          () -> assertEquals(k[0], k[4], EPSILON),
          () -> assertEquals(0.5 * hw.getWidthPixels() - 0.5, k[2], EPSILON),
          () -> assertEquals(0.5 * hw.getHeightPixels() - 0.5, k[5], EPSILON),
          () -> assertEquals(0.0, d[2], EPSILON),
          () -> assertEquals(0.0, d[3], EPSILON));
    }
    SimCamera ll4 = new SimCamera(LimelightHardware.LIMELIGHT_4);
    double[] center = ll4.project(new Translation3d(2.0, 0.0, 0.0));
    double[] left = ll4.project(new Translation3d(2.0, 0.5, 0.0));
    double[] right = ll4.project(new Translation3d(2.0, -0.5, 0.0));
    assertAll(
        () -> assertEquals(0.5 * ll4.width - 0.5, center[0], EPSILON),
        () -> assertEquals(0.5 * ll4.height - 0.5, center[1], EPSILON),
        () -> assertEquals(center[0] - left[0], right[0] - center[0], EPSILON),
        () -> assertEquals(left[1], right[1], EPSILON),
        () -> assertFalse(LimelightHardware.LIMELIGHT_3G.hasIMU()),
        () -> assertTrue(LimelightHardware.LIMELIGHT_4.hasIMU()));
  }

  @Test
  void customHardwareBuildsFromFovOrCalibration() {
    LimelightHardware pinhole = new LimelightHardware(1280, 800, 80.0, 90.0);
    SimCamera cam = new SimCamera(pinhole);
    assertAll(
        () -> assertEquals("Custom", pinhole.getLabel()),
        () -> assertEquals(1280, pinhole.getWidthPixels()),
        () -> assertEquals(800, pinhole.getHeightPixels()),
        () -> assertEquals(90.0, pinhole.getFrameRateHz(), EPSILON),
        () -> assertEquals(80.0, cam.hfovDegrees(), EPSILON),
        () -> assertFalse(pinhole.hasIMU()));

    double[] k = {800, 0, 639.5, 0, 800, 399.5, 0, 0, 1};
    double[] d = {0.1, -0.2, 0, 0, 0.05};
    LimelightHardware calibrated = new LimelightHardware(1280, 800, 60.0, k, d, true, 99);
    k[0] = 0; // defensive copy check
    assertAll(
        () -> assertEquals(800.0, calibrated.getCameraMatrix()[0], EPSILON),
        () -> assertEquals(0.1, calibrated.getDistortion()[0], EPSILON),
        () -> assertTrue(calibrated.hasIMU()),
        () -> assertEquals(99, calibrated.getHardwareType()),
        () ->
            assertThrows(
                IllegalArgumentException.class, () -> new LimelightHardware(0, 800, 80, 60)),
        () ->
            assertThrows(
                IllegalArgumentException.class, () -> new LimelightHardware(1280, 800, 180, 60)),
        () ->
            assertThrows(
                IllegalArgumentException.class,
                () -> new LimelightHardware(1280, 800, 60, new double[4], d)));

    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, pinhole)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      NetworkTableInstance.getDefault().flushLocal();
      LimelightResults results = camera.getLatestResults();
      assertAll(
          () -> assertArrayEquals(new int[] {1}, sim.getVisibleTagIds()),
          () -> assertEquals(80.0, results.intrinsics.hfovDegrees, EPSILON));
    }
  }

  @Test
  void strongRadialDistortionDoesNotFoldOffAxisPointsBackIntoImage() {
    SimCamera c310 = new SimCamera(LimelightHardware.LOGITECH_C310);
    // Point 60 degrees off-axis is well outside C310's ~48 degree HFOV.
    double[] pixel = c310.project(new Translation3d(1.0, Math.tan(Math.toRadians(60)), 0.0));
    assertEquals(0, pixel.length);
  }

  @Test
  void priorityFilterOrientationAndSharedMapContracts() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      // Missing priority ID zeroes tx/ty/ta and reports primary tag -1 while keeping MegaTag.
      camera.setPriorityTagIdOverride(99);
      nt.flushLocal();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults missingPriority = camera.getLatestResults();
      assertAll(
          () -> assertEquals(-1, missingPriority.getPrimaryTagId()),
          () -> assertEquals(0.0, missingPriority.targetAreaPercent, EPSILON),
          () -> assertEquals(1, missingPriority.fiducialTargets.length),
          () -> assertTrue(camera.getPoseEstimate(PoseEstimateType.MT1_WPIBLUE).isValid()));
      camera.clearPriorityTagIdOverride();

      // fiducial_id_filters_set replaces (does not intersect) pipeline fiducial_idfilters.
      sim.withPipeline(
          0,
          PipelineConfiguration.fromString(
              "{\"pipeline_type\":\"pipe_fiducial\",\"fiducial_idfilters\":[2]}"));
      camera.setFiducialIdFiltersOverride(new int[] {1});
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      assertArrayEquals(new int[] {1}, sim.getVisibleTagIds());
      camera.clearFiducialIdFiltersOverride();
      sim.clearPipeline(0);

      // Opting out of shared orientation ignores limelightshared even when own pose is unset.
      Limelight.setSharedRobotOrientation(30);
      camera.setUseSharedOrientation(false);
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(
          0.0,
          Math.toDegrees(
              camera
                  .getLatestResults()
                  .getRobotPose(PoseEstimateType.MT2_WPIBLUE)
                  .getRotation()
                  .getZ()),
          EPSILON);
      camera.setUseSharedOrientation(true);

      // Clearing the shared map reverts to the explicit map and reports SharedMapState.OFF.
      Limelight.setSharedMap(FieldMap.fromString(FIELD_MAP));
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertEquals(SharedMapState.ACTIVE, camera.getLatestResults().sharedMapState);

      Limelight.clearSharedMap();
      nt.flushLocal();
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults cleared = camera.getLatestResults();
      assertAll(
          () -> assertFalse(cleared.sharedMapActive),
          () -> assertEquals(SharedMapState.OFF, cleared.sharedMapState),
          () -> assertArrayEquals(new int[] {1}, sim.getVisibleTagIds()));
    } finally {
      Limelight.setSharedRobotOrientation(0);
      Limelight.clearSharedMap();
    }
  }

  @Test
  void fieldMapWithLargeEmbeddedImageParsesCleanly() {
    String mapWithPng =
        "{\"pngBase64\":\"data:image/png;base64,"
            + "A".repeat(70_000)
            + "\",\"fiducials\":[{\"family\":\"apriltag3_36h11_classic\",\"id\":1,\"size\":165.1,"
            + "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1]}],"
            + "\"type\":\"frc\",\"fieldlength\":16.541,\"fieldwidth\":8.069}";
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(mapWithPng))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      assertArrayEquals(new int[] {1}, sim.getVisibleTagIds());
    }
  }

  @Test
  void fieldMapWithEmbeddedGltfParsesCleanly() {
    String mapWithGltf =
        "{\"pngBase64\":\"data:image/png;base64,"
            + "A".repeat(70_000)
            + "\",\"glbBase64\":\"data:model/gltf-binary;base64,"
            + "A".repeat(120_000)
            + "\",\"fiducials\":[{\"family\":\"apriltag3_36h11_classic\",\"id\":1,\"size\":165.1,"
            + "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1]}],"
            + "\"type\":\"frc\",\"fieldlength\":16.541,\"fieldwidth\":8.069}";
    String name = cameraName();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(mapWithGltf))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      assertArrayEquals(new int[] {1}, sim.getVisibleTagIds());
    }
  }

  @Test
  void centeredOriginSupportsFlippedMapsAndCenteredTelemetry() {
    String flippedMap =
        """
        {"fiducials":[
          {"family":"apriltag3_36h11_classic","id":1,"size":165.1,
           "transform":[1,0,0,-2, 0,1,0,0, 0,0,1,0.5, 0,0,0,1],"unique":true}],
         "type":"frc","fieldlength":16.0,"fieldwidth":8.0}
        """;
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    TelemetryRegistry.reset();
    TelemetryRegistry.registerBackend("", new NetworkTablesTelemetryBackend(nt, "/Telemetry"));
    Pose2d robotCentered = new Pose2d(-0.5, 0.25, Rotation2d.fromDegrees(180.0));
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withOrigin(LimelightSim.Origin.CENTERED)
                .withPixelNoise(0)
                .withFieldMap(FieldMap.fromString(flippedMap))
                .withCameraPose(CAMERA_POSE)) {
      Limelight.setSharedRobotOrientation(180.0);
      nt.flushLocal();
      sim.update(robotCentered);
      sim.logTelemetry();
      nt.flushLocal();
      NetworkTable viz = nt.getTable("/Telemetry/limelight_sim/" + name);
      Pose2d loggedRobot;
      Pose3d[] loggedMap;
      try (var robotSub = viz.getStructTopic("robotPose", Pose2d.struct).subscribe(Pose2d.ZERO);
          var mapSub = viz.getStructArrayTopic("mapTags", Pose3d.struct).subscribe(new Pose3d[0])) {
        loggedRobot = robotSub.get();
        loggedMap = mapSub.get();
      }
      final PoseEstimate mt1 = camera.getPoseEstimate(PoseEstimateType.MT1_CENTERED);
      final PoseEstimate mt2 = camera.getPoseEstimate(PoseEstimateType.MT2_CENTERED);
      final Pose2d finalRobot = loggedRobot;
      final Pose3d[] finalMap = loggedMap;
      assertAll(
          () -> assertArrayEquals(new int[] {1}, sim.getVisibleTagIds()),
          () -> assertTrue(mt1.isValid()),
          () -> assertEquals(-0.5, mt1.pose.getX(), EPSILON),
          () -> assertEquals(0.25, mt1.pose.getY(), EPSILON),
          () -> assertEquals(180.0, Math.abs(mt1.pose.getRotation().getDegrees()), EPSILON),
          () -> assertTrue(mt2.isValid()),
          () -> assertEquals(-0.5, mt2.pose.getX(), EPSILON),
          () -> assertEquals(0.25, mt2.pose.getY(), EPSILON),
          () -> assertEquals(-0.5, finalRobot.getX(), EPSILON),
          () -> assertEquals(0.25, finalRobot.getY(), EPSILON),
          () -> assertEquals(1, finalMap.length),
          () -> assertEquals(-2.0, finalMap[0].getX(), EPSILON));

      // WPIRED origin accepts red-origin input poses and logs red-origin map tags.
      sim.withOrigin(LimelightSim.Origin.WPIRED);
      stepFrame();
      sim.update(new Pose2d(8.5, 3.75, Rotation2d.fromDegrees(0.0)));
      sim.logTelemetry();
      nt.flushLocal();
      final PoseEstimate redMt1 = camera.getPoseEstimate(PoseEstimateType.MT1_WPIRED);
      Pose3d[] redMap;
      try (var mapSub =
          viz.getStructArrayTopic("mapTags", Pose3d.struct).subscribe(new Pose3d[0])) {
        redMap = mapSub.get();
      }
      final Pose3d[] finalRedMap = redMap;
      assertAll(
          () -> assertArrayEquals(new int[] {1}, sim.getVisibleTagIds()),
          () -> assertTrue(redMt1.isValid()),
          () -> assertEquals(8.5, redMt1.pose.getX(), EPSILON),
          () -> assertEquals(3.75, redMt1.pose.getY(), EPSILON),
          () -> assertEquals(10.0, finalRedMap[0].getX(), EPSILON));
    } finally {
      Limelight.setSharedRobotOrientation(0);
      TelemetryRegistry.reset();
    }
  }

  @Test
  void orientationInterpolatesAtCaptureTimeAndLongLatencyRetainsHistory() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0.0)
                .withCaptureLatencyMillis(200, 200)
                .withTargetingLatencyMillis(400, 400)
                .withFrameRateHz(50.0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      for (int step = 0; step <= 40; step++) {
        if (step > 0) {
          stepFrame();
        }
        double t = step * 0.020;
        double x = 7.0 + t;
        double yawDeg = -10.0 + 25.0 * t;
        Limelight.setSharedRobotOrientation(yawDeg);
        nt.flushLocal();
        sim.update(new Pose2d(x, 4.0, Rotation2d.fromDegrees(yawDeg)));
        nt.flushLocal();
      }
      LimelightResults results = camera.getLatestResults();
      PoseEstimate mt2 = camera.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
      // Latest t = 0.80 s; capture timestamp = 0.20 s -> x = 7.20 m, yaw = -5.0 deg.
      assertAll(
          () -> assertTrue(mt2.isValid()),
          () -> assertEquals(7.20, mt2.pose.getX(), 1e-3),
          () -> assertEquals(4.0, mt2.pose.getY(), 1e-3),
          () -> assertEquals(-5.0, mt2.pose.getRotation().getDegrees(), 1e-3),
          () -> assertEquals(-5.0, results.robotOrientation.interpolatedYawDegrees, 1e-3));
    } finally {
      Limelight.setSharedRobotOrientation(0);
    }
  }

  @Test
  void fiducialPixelCoordinatesNoisyCornersAndWideFovPinhole() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(7)
                .withPixelNoise(0.0)
                .withPipeline(
                    0,
                    PipelineConfiguration.fromString(
                        "{\"pipeline_type\":\"pipe_fiducial\",\"send_corners\":1}"))
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      LimelightResults clean = camera.getLatestResults();
      assertEquals(1, clean.fiducialTargets.length);
      double[][] cleanCorners = clean.fiducialTargets[0].corners;
      assertAll(
          () -> assertEquals(639.5, clean.fiducialTargets[0].txPixels, 1e-2),
          () -> assertEquals(399.5, clean.fiducialTargets[0].tyPixels, 1e-2),
          () -> assertEquals(4, cleanCorners.length));

      sim.withPixelNoise(3.0);
      stepFrame();
      sim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      double[][] noisyCorners = camera.getLatestResults().fiducialTargets[0].corners;
      double maxDiff = 0.0;
      for (int i = 0; i < 4; i++) {
        maxDiff =
            Math.max(
                maxDiff,
                Math.hypot(
                    noisyCorners[i][0] - cleanCorners[i][0],
                    noisyCorners[i][1] - cleanCorners[i][1]));
      }
      assertTrue(maxDiff > 0.1, "expected corner noise, got maxDiff=" + maxDiff);
    }

    // Distortion-free 160-degree camera sees an edge tag past r = 4 (at (1, 5, 0) in camera frame).
    String edgeTagMap =
        """
        {"fiducials":[
          {"family":"apriltag3_36h11_classic","id":1,"size":165.1,
           "transform":[-1,0,0,1, 0,-1,0,5, 0,0,1,0.5, 0,0,0,1],
           "unique":true}],
         "type":"frc","fieldlength":16.0,"fieldwidth":8.0}
        """;
    try (Limelight wideCam = new Limelight(cameraName());
        LimelightSim wideSim =
            new LimelightSim(wideCam, new LimelightHardware(1280, 800, 160.0, 90.0))
                .withPixelNoise(0.0)
                .withMaxRangeMeters(10.0)
                .withMaxViewAngleDegrees(89.0)
                .withFieldMap(FieldMap.fromString(edgeTagMap))
                .withCameraPose(CAMERA_POSE)) {
      wideSim.update(ROBOT_AT_CENTER);
      nt.flushLocal();
      assertArrayEquals(new int[] {1}, wideSim.getVisibleTagIds());
    }

    try (Limelight pitchedCam = new Limelight(cameraName());
        LimelightSim pitchedSim =
            new LimelightSim(pitchedCam, LimelightHardware.LIMELIGHT_4)
                .withCaptureLatencyMillis(0, 0)
                .withTargetingLatencyMillis(0, 0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(
                    new Pose3d(
                        0.0,
                        0.0,
                        0.5,
                        new Rotation3d(0.0, Math.toRadians(15.0), Math.toRadians(90.0))))) {
      pitchedSim.update(new Pose3d(0.0, 0.0, 0.0, new Rotation3d(0.0, 0.0, Math.toRadians(30.0))));
      nt.flushLocal();
      var imu = pitchedCam.getLatestResults().imu;
      assertAll(
          () -> assertEquals(0.0, imu.rollDegrees, 1e-3),
          () -> assertEquals(15.0, imu.pitchDegrees, 1e-3),
          () -> assertEquals(0.0, imu.yawDegrees, 1e-3),
          () -> assertEquals(-9.81 * Math.sin(Math.toRadians(15.0)), imu.accelX, 1e-3));
      stepFrame();
      pitchedSim.withCameraPose(CAMERA_POSE);
      pitchedSim.update(new Pose3d(0.0, 0.0, 0.0, new Rotation3d(Math.toRadians(5.0), 0.0, 0.0)));
      nt.flushLocal();
      assertEquals(5.0, pitchedCam.getLatestResults().imu.rollDegrees, 1e-3);
    }
  }

  @Test
  void imuModesSeedOffsetAndDriveMegaTag2() {
    String name = cameraName();
    NetworkTableInstance nt = NetworkTableInstance.getDefault();
    try (Limelight camera = new Limelight(name);
        LimelightSim sim =
            new LimelightSim(camera, LimelightHardware.LIMELIGHT_4)
                .withSeed(1)
                .withPixelNoise(0.0)
                .withCaptureLatencyMillis(0, 0)
                .withTargetingLatencyMillis(0, 0)
                .withFieldMap(FieldMap.fromString(FIELD_MAP))
                .withCameraPose(CAMERA_POSE)) {
      // Raw IMU yaw boots at 0 deg even when the robot starts at 10 deg on the field.
      camera.setIMUMode(IMUMode.INTERNAL);
      nt.flushLocal();
      sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(10.0)));
      nt.flushLocal();
      LimelightResults booted = camera.getLatestResults();
      assertAll(
          () -> assertEquals(IMUMode.INTERNAL, booted.robotOrientation.imuMode),
          () -> assertEquals(0.0, booted.imu.yawDegrees, 1e-3),
          () -> assertEquals(0.0, booted.imu.yawOffsetDegrees, 1e-3),
          () -> assertEquals(0.0, booted.imu.robotYawDegrees, 1e-3));

      // Mode 1 seeds yaw_offset = rawImuYaw - externalYaw; Mode 2 then tracks turns from it.
      camera.setIMUMode(IMUMode.EXTERNAL_SEED_INTERNAL);
      Limelight.setSharedRobotOrientation(10.0);
      nt.flushLocal();
      stepFrame();
      sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(10.0)));
      nt.flushLocal();
      LimelightResults seeded = camera.getLatestResults();
      assertAll(
          () -> assertEquals(-10.0, seeded.imu.yawOffsetDegrees, 1e-3),
          () -> assertEquals(10.0, seeded.imu.robotYawDegrees, 1e-3),
          () -> assertEquals(0.0, seeded.imu.yawDegrees, 1e-3));

      camera.setIMUMode(IMUMode.INTERNAL);
      Limelight.setSharedRobotOrientation(0.0);
      nt.flushLocal();
      stepFrame();
      sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(15.0)));
      nt.flushLocal();
      LimelightResults afterTurn = camera.getLatestResults();
      PoseEstimate internalMt2 = camera.getPoseEstimate(PoseEstimateType.MT2_WPIBLUE);
      assertAll(
          () -> assertEquals(-10.0, afterTurn.imu.yawOffsetDegrees, 1e-3),
          () -> assertEquals(5.0, afterTurn.imu.yawDegrees, 1e-3),
          () -> assertEquals(15.0, afterTurn.imu.robotYawDegrees, 1e-3),
          () -> assertEquals(15.0, afterTurn.robotOrientation.interpolatedYawDegrees, 1e-3),
          () -> assertTrue(internalMt2.isValid()),
          () -> assertEquals(8.0, internalMt2.pose.getX(), 1e-3),
          () -> assertEquals(4.0, internalMt2.pose.getY(), 1e-3),
          () -> assertEquals(15.0, internalMt2.pose.getRotation().getDegrees(), 1e-3));

      // Mode 3 (INTERNAL_MT1_ASSIST) pulls an erroneous offset back toward MT1 yaw (15 deg).
      camera.setIMUMode(IMUMode.EXTERNAL_SEED_INTERNAL);
      Limelight.setSharedRobotOrientation(30.0);
      nt.flushLocal();
      stepFrame();
      sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(15.0)));
      nt.flushLocal();
      assertEquals(-25.0, camera.getLatestResults().imu.yawOffsetDegrees, 1e-3);

      camera.setIMUMode(IMUMode.INTERNAL_MT1_ASSIST);
      camera.setIMUAssistAlpha(0.05);
      nt.flushLocal();
      for (int i = 0; i < 15; i++) {
        stepFrame();
        sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(15.0)));
        nt.flushLocal();
      }
      assertTrue(camera.getLatestResults().imu.yawOffsetDegrees > -16.0);

      // Mode 4 (INTERNAL_EXTERNAL_ASSIST) pulls yaw toward external heading (25 deg).
      camera.setIMUMode(IMUMode.INTERNAL_EXTERNAL_ASSIST);
      Limelight.setSharedRobotOrientation(25.0);
      nt.flushLocal();
      for (int i = 0; i < 30; i++) {
        stepFrame();
        sim.update(new Pose2d(8.0, 4.0, Rotation2d.fromDegrees(15.0)));
        nt.flushLocal();
      }
      assertTrue(camera.getLatestResults().imu.robotYawDegrees > 23.0);
    } finally {
      Limelight.setSharedRobotOrientation(0);
    }
  }

  private static void stepFrame() {
    SimHooks.stepTiming(0.020);
  }

  private static String cameraName() {
    return "sim-test-" + CAMERA_NUMBER.incrementAndGet();
  }
}
