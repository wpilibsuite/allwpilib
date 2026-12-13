// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.api.Test;
import org.wpilib.driverstation.RobotState;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.system.Filesystem;

class LimelightControlAndGeometryTest {
  private static final double EPSILON = 1e-9;
  private static final AtomicInteger CAMERA_NUMBER = new AtomicInteger();

  // Ensure the HAL is initialized before publishing on shared NetworkTables topics so timestamps
  // use a consistent clock across test classes in the same JVM.
  @BeforeAll
  static void startHal() {
    // The first use of the Driver Station starts the HAL.
    assertFalse(RobotState.isEnabled());
  }

  @Test
  void controlMethodsPublishTheDocumentedValues() {
    String name = "control-test-" + CAMERA_NUMBER.incrementAndGet();
    NetworkTable table = NetworkTableInstance.getDefault().getTable(name);
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF)) {
      limelight.setPipelineIndex(42);
      limelight.setPriorityTagIdOverride(-5);
      limelight.setLEDMode(LEDMode.FORCE_BLINK);
      limelight.setCropWindowOverride(2, -2, 0.5, -0.5);
      limelight.setKeystoneOverride(2, -2);
      limelight.setFiducial3DOffsetOverride(0.1, -0.2, 0.3);
      limelight.setRobotOrientation(10, 20, 30, 40, 50, 60, false);
      limelight.setIMUMode(IMUMode.INTERNAL_EXTERNAL_ASSIST);
      limelight.setIMUAssistAlpha(2);
      limelight.setThrottle(-1);
      limelight.setFiducialIdFiltersOverride(new int[] {-1, 4, 9});
      limelight.setFiducialDownscalingOverride(DownscaleOverride.X3);
      limelight.setCameraPoseRobotSpaceOverride(1, 2, 3, 4, 5, 6, false);
      limelight.setPythonScriptData(new double[] {7, 8, 9});
      limelight.triggerSnapshot();
      limelight.triggerSnapshot();
      limelight.resetCounter();
      limelight.resetCounter();
      limelight.resetCounter();
      limelight.setRewindEnabled(false);
      limelight.triggerRewindCapture(200);
      limelight.triggerRewindCapture(0);

      assertAll(
          () -> assertEquals(9, table.getEntry("pipeline").getDouble(-1), EPSILON),
          () -> assertEquals(-1, table.getEntry("priorityid").getDouble(0), EPSILON),
          () -> assertEquals(2, table.getEntry("ledMode").getDouble(-1), EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {-1, 1, -0.5, 0.5},
                  table.getEntry("crop").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {0.95, -0.95},
                  table.getEntry("keystone_set").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {0.1, -0.2, 0.3},
                  table.getEntry("fiducial_offset_set").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {10, 20, 30, 40, 50, 60},
                  table.getEntry("robot_orientation_set").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertEquals(1, table.getEntry("robot_orientation_ignoreshared_set").getInteger(-1)),
          () -> assertEquals(4, table.getEntry("imumode_set").getDouble(-1), EPSILON),
          () -> assertEquals(1, table.getEntry("imuassistalpha_set").getDouble(-1), EPSILON),
          () -> assertEquals(0, table.getEntry("throttle_set").getDouble(-1), EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {4, 9},
                  table.getEntry("fiducial_id_filters_set").getDoubleArray(new double[0]),
                  EPSILON),
          () -> assertEquals(4, table.getEntry("fiducial_downscale_set").getDouble(-1), EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {1, 2, 3, 4, 5, 6},
                  table.getEntry("camerapose_robotspace_set").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {7, 8, 9},
                  table.getEntry("llrobot").getDoubleArray(new double[0]),
                  EPSILON),
          () -> assertEquals(2, table.getEntry("snapshot").getDouble(-1), EPSILON),
          () -> assertEquals(3, table.getEntry("reset_counter_set").getDouble(-1), EPSILON),
          () -> assertEquals(0, table.getEntry("rewind_enable_set").getDouble(-1), EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {2, 1},
                  table.getEntry("capture_rewind").getDoubleArray(new double[0]),
                  EPSILON));

      limelight.setUseSharedOrientation(true);
      assertEquals(0, table.getEntry("robot_orientation_ignoreshared_set").getInteger(-1));

      limelight.setFiducial3DOffsetOverride(new Translation3d(0.4, 0.5, 0.6));
      assertArrayEquals(
          new double[] {0.4, 0.5, 0.6},
          table.getEntry("fiducial_offset_set").getDoubleArray(new double[0]),
          EPSILON);

      limelight.clearPriorityTagIdOverride();
      limelight.clearFiducialIdFiltersOverride();
      limelight.clearFiducial3DOffsetOverride();
      limelight.clearCropWindowOverride();
      limelight.clearKeystoneOverride();
      limelight.clearFiducialDownscalingOverride();
      limelight.clearCameraPoseRobotSpaceOverride();
      assertAll(
          () -> assertEquals(-1, table.getEntry("priorityid").getDouble(0), EPSILON),
          () ->
              assertEquals(
                  0,
                  table
                      .getEntry("fiducial_id_filters_set")
                      .getDoubleArray(new double[] {9})
                      .length),
          () ->
              assertArrayEquals(
                  new double[] {0, 0, 0},
                  table.getEntry("fiducial_offset_set").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {-1, 1, -1, 1},
                  table.getEntry("crop").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {0, 0},
                  table.getEntry("keystone_set").getDoubleArray(new double[0]),
                  EPSILON),
          () -> assertEquals(0, table.getEntry("fiducial_downscale_set").getDouble(-1), EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {0, 0, 0, 0, 0, 0},
                  table.getEntry("camerapose_robotspace_set").getDoubleArray(new double[0]),
                  EPSILON));
    }
  }

  @Test
  void nullCameraPoseConstructorPublishesNothing() {
    try (Limelight limelight = new Limelight("control-null-pose", (Pose3d) null)) {
      NetworkTable table = NetworkTableInstance.getDefault().getTable("control-null-pose");
      assertEquals(
          0, table.getEntry("camerapose_robotspace_set").getDoubleArray(new double[0]).length);
    }
  }

  @Test
  void targetPoseAccessorsConvertArraysToPose3d() {
    FiducialTarget tag = new FiducialTarget();
    tag.cameraPoseTargetSpace = new double[] {1, 2, 3, 0, 0, 90};
    tag.robotPoseFieldSpaceMT2 = new double[] {4, 5, 6, 0, 0, 0};
    Pose3d cam = tag.getCameraPoseTargetSpace();
    assertAll(
        () -> assertEquals(1, cam.getX(), EPSILON),
        () -> assertEquals(2, cam.getY(), EPSILON),
        () -> assertEquals(3, cam.getZ(), EPSILON),
        () -> assertEquals(Math.toRadians(90), cam.getRotation().getZ(), EPSILON),
        () -> assertEquals(4, tag.getRobotPoseFieldSpaceMT2().getX(), EPSILON),
        () -> assertEquals(new Pose3d(), tag.getTargetPoseRobotSpace()));

    RetroTarget retro = new RetroTarget();
    retro.robotPoseFieldSpace = new double[] {7, 8, 9, 0, 0, 0};
    assertEquals(7, retro.getRobotPoseFieldSpace().getX(), EPSILON);
  }

  @Test
  void sharedOrientationPublishesOnceForAllCameras() {
    try {
      Limelight.setSharedRobotOrientation(1, 2, 3, 4, 5, 6);

      double[] orientation =
          NetworkTableInstance.getDefault()
              .getTable("limelightshared")
              .getEntry("robot_orientation_set")
              .getDoubleArray(new double[0]);

      assertArrayEquals(new double[] {1, 2, 3, 4, 5, 6}, orientation, EPSILON);

      Limelight.setSharedRobotOrientation(Rotation2d.fromDegrees(90));
      Limelight.setSharedRobotOrientation((Rotation2d) null);
      double[] rotationOrientation =
          NetworkTableInstance.getDefault()
              .getTable("limelightshared")
              .getEntry("robot_orientation_set")
              .getDoubleArray(new double[0]);
      assertArrayEquals(new double[] {90, 0, 0, 0, 0, 0}, rotationOrientation, EPSILON);
    } finally {
      Limelight.setSharedRobotOrientation(0);
    }
  }

  @Test
  void pipelineConfigurationOverridePublishesContentsAndEnableFlag() throws IOException {
    String name = "control-test-" + CAMERA_NUMBER.incrementAndGet();
    NetworkTable table = NetworkTableInstance.getDefault().getTable(name);
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF)) {
      limelight.setPipelineConfigurationOverride(PipelineConfiguration.fromString("vpr-contents"));
      limelight.setPipelineIndex(99);

      assertAll(
          () -> assertEquals("vpr-contents", table.getEntry("codepipeline_set").getString("")),
          () -> assertEquals(1, table.getEntry("codepipeline_enable_set").getInteger(-1)),
          () -> assertEquals(9, table.getEntry("pipeline").getDouble(-1), EPSILON));

      limelight.setPipelineConfigurationOverride(
          PipelineConfiguration.fromString("vpr-staged"), false);
      assertAll(
          () -> assertEquals("vpr-staged", table.getEntry("codepipeline_set").getString("")),
          () -> assertEquals(0, table.getEntry("codepipeline_enable_set").getInteger(-1)));

      limelight.setUsePipelineConfigurationOverride(true);
      assertEquals(1, table.getEntry("codepipeline_enable_set").getInteger(-1));

      limelight.setUsePipelineConfigurationOverride(false);
      assertEquals(0, table.getEntry("codepipeline_enable_set").getInteger(-1));

      limelight.clearPipelineConfigurationOverride();
      assertEquals("", table.getEntry("codepipeline_set").getString("unset"));
    }
  }

  @Test
  void pipelineConfigurationWrapperFrontLoadsIoAndValidation() throws IOException {
    String name = "control-test-" + CAMERA_NUMBER.incrementAndGet();
    NetworkTable table = NetworkTableInstance.getDefault().getTable(name);
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF)) {
      PipelineConfiguration fromString = PipelineConfiguration.fromString("vpr-wrapped");
      assertAll(
          () -> assertTrue(fromString.isValid()),
          () -> assertEquals("vpr-wrapped".length(), fromString.getSizeBytes()));
      limelight.setPipelineConfigurationOverride(fromString);
      assertEquals("vpr-wrapped", table.getEntry("codepipeline_set").getString(""));

      Path file = deployFile(name + "-wrapped.vpr", "vpr-wrapped-deploy");
      try {
        PipelineConfiguration fromDeploy =
            PipelineConfiguration.fromDeployDirectory(name + "-wrapped");
        assertTrue(fromDeploy.isValid());
        limelight.setPipelineConfigurationOverride(fromDeploy);
        assertEquals("vpr-wrapped-deploy", table.getEntry("codepipeline_set").getString(""));
      } finally {
        Files.deleteIfExists(file);
      }

      PipelineConfiguration missing = PipelineConfiguration.fromDeployDirectory(name + "-missing");
      PipelineConfiguration oversize =
          PipelineConfiguration.fromString(
              "x".repeat(Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES + 1));
      PipelineConfiguration fromNull = PipelineConfiguration.fromString(null);
      PipelineConfiguration fromEmpty = PipelineConfiguration.fromString("");
      PipelineConfiguration fromEmptyName = PipelineConfiguration.fromDeployDirectory("");
      assertAll(
          () -> assertFalse(missing.isValid()),
          () -> assertFalse(oversize.isValid()),
          () -> assertFalse(fromNull.isValid()),
          () -> assertFalse(fromEmpty.isValid()),
          () -> assertEquals(LoadStatus.NO_CONTENTS, fromEmpty.getLoadStatus()),
          () -> assertEquals(LoadStatus.NO_CONTENTS, fromEmptyName.getLoadStatus()),
          () -> assertEquals(0, oversize.getSizeBytes()),
          () -> assertEquals(LoadStatus.READ_FAILED, missing.getLoadStatus()),
          () -> assertEquals(LoadStatus.TOO_LARGE, oversize.getLoadStatus()),
          () -> assertEquals(LoadStatus.NO_CONTENTS, fromNull.getLoadStatus()),
          () -> assertEquals(LoadStatus.OK, fromString.getLoadStatus()));

      limelight.setPipelineConfigurationOverride(missing);
      limelight.setPipelineConfigurationOverride(null);
      assertEquals("vpr-wrapped-deploy", table.getEntry("codepipeline_set").getString(""));
    }
  }

  @Test
  void sharedMapPublishesOnceForAllCameras() {
    NetworkTable shared = NetworkTableInstance.getDefault().getTable("limelightshared");

    Limelight.setSharedMap(FieldMap.fromString("fmap-contents"));
    assertEquals("fmap-contents", shared.getEntry("map_set").getString(""));

    Limelight.setSharedMap(null);
    assertEquals("fmap-contents", shared.getEntry("map_set").getString(""));

    Limelight.clearSharedMap();
    assertEquals("", shared.getEntry("map_set").getString("unset"));
  }

  @Test
  void fieldMapWrapperFrontLoadsIoAndValidation() throws IOException {
    NetworkTable shared = NetworkTableInstance.getDefault().getTable("limelightshared");

    FieldMap fromString = FieldMap.fromString("fmap-wrapped");
    assertAll(
        () -> assertTrue(fromString.isValid()),
        () -> assertEquals("fmap-wrapped".length(), fromString.getSizeBytes()));
    Limelight.setSharedMap(fromString);
    assertEquals("fmap-wrapped", shared.getEntry("map_set").getString(""));

    FieldMap fromEmpty = FieldMap.fromString("");
    FieldMap fromEmptyName = FieldMap.fromDeployDirectory("");
    assertAll(
        () -> assertFalse(fromEmpty.isValid()),
        () -> assertEquals(LoadStatus.NO_CONTENTS, fromEmpty.getLoadStatus()),
        () -> assertEquals(LoadStatus.NO_CONTENTS, fromEmptyName.getLoadStatus()));
    Limelight.setSharedMap(fromEmpty);
    assertEquals("fmap-wrapped", shared.getEntry("map_set").getString(""));

    Path file = deployFile("fieldmap-wrapped.fmap", "fmap-wrapped-deploy");
    try {
      FieldMap fromDeploy = FieldMap.fromDeployDirectory("fieldmap-wrapped");
      assertTrue(fromDeploy.isValid());
      Limelight.setSharedMap(fromDeploy);
      assertEquals("fmap-wrapped-deploy", shared.getEntry("map_set").getString(""));
    } finally {
      Files.deleteIfExists(file);
    }

    FieldMap missing = FieldMap.fromDeployDirectory("fieldmap-missing");
    FieldMap oversize = FieldMap.fromString("x".repeat(Limelight.MAX_SHARED_MAP_BYTES + 1));
    FieldMap fromNull = FieldMap.fromString(null);
    assertAll(
        () -> assertFalse(missing.isValid()),
        () -> assertFalse(oversize.isValid()),
        () -> assertFalse(fromNull.isValid()),
        () -> assertEquals(0, oversize.getSizeBytes()));

    try {
      Limelight.setSharedMap(missing);
      Limelight.setSharedMap(null);
      assertEquals("fmap-wrapped-deploy", shared.getEntry("map_set").getString(""));
    } finally {
      Limelight.clearSharedMap();
    }
  }

  // In simulation the deploy directory is <working dir>/src/main/deploy, so
  // tests place fixtures there and remove them afterwards.
  private static Path deployFile(String fileName, String contents) throws IOException {
    Path deployDir = Filesystem.getDeployDirectory().toPath();
    Files.createDirectories(deployDir);
    return Files.writeString(deployDir.resolve(fileName), contents);
  }

  @Test
  void floatingPointControlsClampInfinities() {
    String name = "control-test-" + CAMERA_NUMBER.incrementAndGet();
    NetworkTable table = NetworkTableInstance.getDefault().getTable(name);
    try (Limelight limelight = new Limelight(name).withTelemetry(TelemetryMode.OFF)) {
      limelight.setIMUAssistAlpha(Double.POSITIVE_INFINITY);
      limelight.setCropWindowOverride(
          Double.NEGATIVE_INFINITY,
          Double.POSITIVE_INFINITY,
          Double.NEGATIVE_INFINITY,
          Double.POSITIVE_INFINITY);
      limelight.setKeystoneOverride(Double.NEGATIVE_INFINITY, Double.POSITIVE_INFINITY);

      assertAll(
          () -> assertEquals(1, table.getEntry("imuassistalpha_set").getDouble(-1), EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {-1, 1, -1, 1},
                  table.getEntry("crop").getDoubleArray(new double[0]),
                  EPSILON),
          () ->
              assertArrayEquals(
                  new double[] {-0.95, 0.95},
                  table.getEntry("keystone_set").getDoubleArray(new double[0]),
                  EPSILON));
    }
  }

  @Test
  void geometryConversionsUseMetersAndDegrees() {
    double[] raw = {1, 2, 3, 10, 20, 30};

    Pose2d pose2d = Limelight.toPose2d(raw);
    Pose3d pose3d = Limelight.toPose3d(raw);

    assertAll(
        () -> assertEquals(1, pose2d.getX(), EPSILON),
        () -> assertEquals(2, pose2d.getY(), EPSILON),
        () -> assertEquals(30, pose2d.getRotation().getDegrees(), EPSILON),
        () -> assertEquals(1, pose3d.getX(), EPSILON),
        () -> assertEquals(2, pose3d.getY(), EPSILON),
        () -> assertEquals(3, pose3d.getZ(), EPSILON),
        () -> assertEquals(Math.toRadians(10), pose3d.getRotation().getX(), EPSILON),
        () -> assertEquals(Math.toRadians(20), pose3d.getRotation().getY(), EPSILON),
        () -> assertEquals(Math.toRadians(30), pose3d.getRotation().getZ(), EPSILON));
  }

  @Test
  void invalidGeometryArraysReturnOriginPoses() {
    Pose2d pose2d = Limelight.toPose2d(new double[] {1, 2});
    Pose3d pose3d = Limelight.toPose3d(null);

    assertAll(
        () -> assertEquals(0, pose2d.getX(), EPSILON),
        () -> assertEquals(0, pose2d.getY(), EPSILON),
        () -> assertEquals(0, pose3d.getX(), EPSILON),
        () -> assertEquals(0, pose3d.getY(), EPSILON),
        () -> assertEquals(0, pose3d.getZ(), EPSILON));
  }

  @Test
  void fiducialDistanceHelpersUseThreeDimensionalTranslation() {
    FiducialTarget target = new FiducialTarget();
    target.targetPoseCameraSpace = new double[] {3, 4, 12, 0, 0, 0};
    target.targetPoseRobotSpace = new double[] {6, 8, 0, 0, 0, 0};

    assertAll(
        () -> assertEquals(13, target.getDistanceToCamera(), EPSILON),
        () -> assertEquals(10, target.getDistanceToRobot(), EPSILON));
  }
}
