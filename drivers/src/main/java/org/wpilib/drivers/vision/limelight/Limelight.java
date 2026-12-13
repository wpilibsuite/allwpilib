// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import org.wpilib.datalog.BooleanLogEntry;
import org.wpilib.datalog.DataLog;
import org.wpilib.datalog.StringLogEntry;
import org.wpilib.driverstation.DriverStationErrors;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Translation2d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.networktables.BooleanPublisher;
import org.wpilib.networktables.DoubleArrayEntry;
import org.wpilib.networktables.DoubleArrayPublisher;
import org.wpilib.networktables.DoubleEntry;
import org.wpilib.networktables.DoublePublisher;
import org.wpilib.networktables.IntegerPublisher;
import org.wpilib.networktables.IntegerSubscriber;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.networktables.PubSubOption;
import org.wpilib.networktables.RawSubscriber;
import org.wpilib.networktables.StringPublisher;
import org.wpilib.networktables.TimestampedRaw;
import org.wpilib.system.DataLogManager;
import org.wpilib.system.Filesystem;
import org.wpilib.util.UsageReporting;

/**
 * Interface to one Limelight camera or Systemcore vision instance over NetworkTables. All 3D data
 * uses right-handed NWU (x forward, y left, z up). Use from a single thread (the robot loop).
 */
public class Limelight implements AutoCloseable {
  static final double[] EMPTY = new double[0];

  /** Length of a pose array: [x, y, z, roll, pitch, yaw]. */
  static final int POSE_ARRAY_LENGTH = 6;

  static final double[][] EMPTY_CORNERS = new double[0][];
  static final Pose2d[] EMPTY_POSES = new Pose2d[0];
  static final Pose3d[] EMPTY_POSES_3D = new Pose3d[0];
  static final int[] REJECTION_FLAGS = {
    PoseEstimateConfig.REJECT_TAG_COUNT,
    PoseEstimateConfig.REJECT_AMBIGUITY,
    PoseEstimateConfig.REJECT_TAG_DISTANCE,
    PoseEstimateConfig.REJECT_TAG_AREA,
    PoseEstimateConfig.REJECT_FIELD_BOUNDS,
    PoseEstimateConfig.REJECT_DECODE_ERROR,
    PoseEstimateConfig.REJECT_NONFINITE,
    PoseEstimateConfig.REJECT_NO_TIMESTAMP,
    PoseEstimateConfig.REJECT_MISSING_POSE,
    PoseEstimateConfig.REJECT_BAD_METADATA,
    PoseEstimateConfig.REJECT_NO_FIELDED_TAGS,
    PoseEstimateConfig.REJECT_STALE
  };
  static final String[] REJECTION_NAMES = {
    "TAG_COUNT",
    "AMBIGUITY",
    "TAG_DISTANCE",
    "TAG_AREA",
    "FIELD_BOUNDS",
    "DECODE_ERROR",
    "NONFINITE",
    "NO_TIMESTAMP",
    "MISSING_POSE",
    "BAD_METADATA",
    "NO_FIELDED_TAGS",
    "STALE"
  };

  /** Default stale frame threshold in seconds. */
  public static final double STALE_FRAME_SECONDS = 0.25;

  // NetworkTables timestamp ticks per second (nanoseconds).
  static final double NT_TICKS_PER_SECOND = 1.0e9;

  /** Highest camera protocol version ("protover") this library supports. */
  public static final int SUPPORTED_PROTOCOL_VERSION = 1;

  /** Maximum size in bytes of a pipeline configuration override. */
  public static final int MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES = 4096;

  /** Maximum size in bytes of a shared field map. */
  public static final int MAX_SHARED_MAP_BYTES = 262144;

  /** Systemcore USB port 0 vision instance name. */
  public static final String SYSTEMCORE_USB0 = "limelightsc0";

  /** Systemcore USB port 1 vision instance name. */
  public static final String SYSTEMCORE_USB1 = "limelightsc1";

  /** Systemcore USB port 2 vision instance name. */
  public static final String SYSTEMCORE_USB2 = "limelightsc2";

  /** Systemcore USB port 3 vision instance name. */
  public static final String SYSTEMCORE_USB3 = "limelightsc3";

  /** Root telemetry table ({@code limelight_telemetry/<name>/}). */
  public static final String TELEMETRY_TABLE = "limelight_telemetry";

  private final String name;
  private final NetworkTable telemetryTable;
  private final RawSubscriber resultsSubscriber;
  private final IntegerSubscriber protocolVersionSubscriber;

  private final DoublePublisher pipelinePublisher;
  private final StringPublisher codePipelinePublisher;
  private final IntegerPublisher codePipelineEnablePublisher;
  private final DoublePublisher priorityIdPublisher;
  private final DoublePublisher ledModePublisher;
  private final DoubleArrayPublisher cropPublisher;
  private final DoubleArrayPublisher keystonePublisher;
  private final DoubleArrayPublisher fiducialOffsetPublisher;
  private final DoubleArrayPublisher robotOrientationPublisher;
  private final IntegerPublisher ignoreSharedOrientationPublisher;
  private final DoublePublisher imuModePublisher;
  private final DoublePublisher imuAssistAlphaPublisher;
  private final DoublePublisher throttlePublisher;
  private final DoubleArrayPublisher fiducialIdFiltersPublisher;
  private final DoublePublisher fiducialDownscalePublisher;
  private final DoubleArrayPublisher cameraPosePublisher;
  private final DoubleArrayPublisher llrobotPublisher;
  private final DoublePublisher rewindEnablePublisher;
  private final DoubleEntry snapshotEntry;
  private final DoubleEntry resetCounterEntry;
  private final DoubleArrayEntry captureRewindEntry;

  private LimelightResults latestResults;
  private volatile long lastDecodedTimestamp = -1;

  private volatile double staleFrameSeconds = STALE_FRAME_SECONDS;
  private boolean protocolWarningPrinted;

  private PoseEstimateConfig megaTag1Config = PoseEstimateConfig.defaultMT1();
  private PoseEstimateConfig megaTag2Config = PoseEstimateConfig.defaultMT2();
  private TelemetryMode telemetryMode = TelemetryMode.LOG_AND_BROADCAST;
  private DataLog telemetryLog;
  private final PoseTelemetry[] poseTelemetry = new PoseTelemetry[PoseEstimateType.values().length];

  // Kept lazy so map_set is only published when setSharedMap() is called.
  private static StringPublisher sharedMapPublisher;
  private static DoubleArrayPublisher sharedOrientationPublisher;

  private PoseCountsTelemetry poseCountsTelemetry;
  private StringPublisher fieldTypeTelemetry;
  private BooleanPublisher connectedTelemetry;
  private BooleanPublisher customCalibrationTelemetry;
  private StringPublisher statusTelemetry;
  private BooleanLogEntry connectedLogTelemetry;
  private BooleanLogEntry customCalibrationLogTelemetry;
  private StringLogEntry statusLogTelemetry;

  /** Creates an interface to the default "limelight" camera. */
  public Limelight() {
    this("limelight");
  }

  /**
   * Creates an interface to the camera with the given NetworkTables name.
   *
   * @param name Camera NetworkTables name.
   */
  public Limelight(String name) {
    if (name == null || name.isEmpty()) {
      name = "limelight";
    }
    this.name = name;
    UsageReporting.reportUsage("Limelight", name);
    LimelightResults.Builder empty = new LimelightResults.Builder();
    empty.fromLiveSubscriber = true;
    this.latestResults = empty.build();
    NetworkTable table = NetworkTableInstance.getDefault().getTable(name);
    this.telemetryTable = NetworkTableInstance.getDefault().getTable(TELEMETRY_TABLE + "/" + name);
    this.resultsSubscriber =
        table
            .getRawTopic("results_msgpack")
            .subscribe(
                "msgpack",
                new byte[0],
                PubSubOption.periodic(0.005),
                PubSubOption.SEND_ALL,
                PubSubOption.pollStorage(20));
    this.protocolVersionSubscriber = table.getIntegerTopic("protover").subscribe(0);
    this.pipelinePublisher = table.getDoubleTopic("pipeline").publish();
    this.codePipelinePublisher = table.getStringTopic("codepipeline_set").publish();
    this.codePipelineEnablePublisher = table.getIntegerTopic("codepipeline_enable_set").publish();
    this.priorityIdPublisher = table.getDoubleTopic("priorityid").publish();
    this.ledModePublisher = table.getDoubleTopic("ledMode").publish();
    this.cropPublisher = table.getDoubleArrayTopic("crop").publish();
    this.keystonePublisher = table.getDoubleArrayTopic("keystone_set").publish();
    this.fiducialOffsetPublisher = table.getDoubleArrayTopic("fiducial_offset_set").publish();
    this.robotOrientationPublisher = table.getDoubleArrayTopic("robot_orientation_set").publish();
    this.ignoreSharedOrientationPublisher =
        table.getIntegerTopic("robot_orientation_ignoreshared_set").publish();
    this.imuModePublisher = table.getDoubleTopic("imumode_set").publish();
    this.imuAssistAlphaPublisher = table.getDoubleTopic("imuassistalpha_set").publish();
    this.throttlePublisher = table.getDoubleTopic("throttle_set").publish();
    this.fiducialIdFiltersPublisher =
        table.getDoubleArrayTopic("fiducial_id_filters_set").publish();
    this.fiducialDownscalePublisher = table.getDoubleTopic("fiducial_downscale_set").publish();
    this.cameraPosePublisher = table.getDoubleArrayTopic("camerapose_robotspace_set").publish();
    this.llrobotPublisher = table.getDoubleArrayTopic("llrobot").publish();
    this.rewindEnablePublisher = table.getDoubleTopic("rewind_enable_set").publish();
    this.snapshotEntry = table.getDoubleTopic("snapshot").getEntry(0);
    this.resetCounterEntry = table.getDoubleTopic("reset_counter_set").getEntry(0);
    this.captureRewindEntry = table.getDoubleArrayTopic("capture_rewind").getEntry(EMPTY);
  }

  /**
   * Creates an interface and overrides the camera pose in robot space.
   *
   * @param name Camera NetworkTables name.
   * @param cameraPoseRobotSpace Camera pose in robot space.
   */
  public Limelight(String name, Pose3d cameraPoseRobotSpace) {
    this(name);
    if (cameraPoseRobotSpace != null) {
      cameraPosePublisher.set(
          new double[] {
            cameraPoseRobotSpace.getX(),
            cameraPoseRobotSpace.getY(),
            cameraPoseRobotSpace.getZ(),
            Math.toDegrees(cameraPoseRobotSpace.getRotation().getX()),
            Math.toDegrees(cameraPoseRobotSpace.getRotation().getY()),
            Math.toDegrees(cameraPoseRobotSpace.getRotation().getZ())
          });
      NetworkTableInstance.getDefault().flush();
    }
  }

  /**
   * Creates an interface and overrides the camera pose in robot space (meters, degrees).
   *
   * @param name Camera NetworkTables name.
   * @param forward Forward offset in meters.
   * @param left Left offset in meters.
   * @param up Up offset in meters.
   * @param rollDegrees Roll in degrees.
   * @param pitchDegrees Pitch in degrees.
   * @param yawDegrees Yaw in degrees.
   */
  public Limelight(
      String name,
      double forward,
      double left,
      double up,
      double rollDegrees,
      double pitchDegrees,
      double yawDegrees) {
    this(name);
    cameraPosePublisher.set(
        new double[] {forward, left, up, rollDegrees, pitchDegrees, yawDegrees});
    NetworkTableInstance.getDefault().flush();
  }

  /**
   * Sets the maximum frame age in seconds before {@link #getStatus} reports {@link Status#STALE}.
   *
   * @param seconds Stale threshold in seconds.
   * @return This instance for chaining.
   */
  public Limelight withStaleFrameThreshold(double seconds) {
    this.staleFrameSeconds = Math.max(0.01, seconds);
    return this;
  }

  /**
   * Sets filtering and standard-deviation config for MegaTag1 estimates (null restores defaults).
   *
   * @param config MegaTag1 pose estimate configuration.
   * @return This instance for chaining.
   */
  public Limelight withPoseEstimateConfigMT1(PoseEstimateConfig config) {
    this.megaTag1Config =
        (config != null) ? new PoseEstimateConfig(config) : PoseEstimateConfig.defaultMT1();
    return this;
  }

  /**
   * Sets filtering and standard-deviation config for MegaTag2 estimates (null restores defaults).
   *
   * @param config MegaTag2 pose estimate configuration.
   * @return This instance for chaining.
   */
  public Limelight withPoseEstimateConfigMT2(PoseEstimateConfig config) {
    this.megaTag2Config =
        (config != null) ? new PoseEstimateConfig(config) : PoseEstimateConfig.defaultMT2();
    return this;
  }

  /**
   * Sets the automatic telemetry mode under {@link #TELEMETRY_TABLE} (null disables telemetry).
   *
   * @param mode Telemetry mode.
   * @return This instance for chaining.
   */
  public Limelight withTelemetry(TelemetryMode mode) {
    TelemetryMode next = mode != null ? mode : TelemetryMode.OFF;
    if (next != telemetryMode || next == TelemetryMode.LOG_ONLY && telemetryLog != null) {
      unpublishTelemetry();
    }
    this.telemetryMode = next;
    this.telemetryLog = null;
    return this;
  }

  /**
   * Switches telemetry to {@link TelemetryMode#LOG_ONLY} writing directly to the given {@link
   * DataLog} (null disables telemetry). Never starts {@code DataLogManager}.
   *
   * @param log Target DataLog, or null to disable telemetry.
   * @return This instance for chaining.
   */
  public Limelight withTelemetry(DataLog log) {
    unpublishTelemetry();
    if (log == null) {
      this.telemetryMode = TelemetryMode.OFF;
      this.telemetryLog = null;
    } else {
      this.telemetryMode = TelemetryMode.LOG_ONLY;
      this.telemetryLog = log;
    }
    return this;
  }

  private void unpublishTelemetry() {
    for (int i = 0; i < poseTelemetry.length; i++) {
      if (poseTelemetry[i] != null) {
        poseTelemetry[i].unpublish();
        poseTelemetry[i] = null;
      }
    }
    if (poseCountsTelemetry != null) {
      poseCountsTelemetry.unpublish();
      poseCountsTelemetry = null;
    }
    if (fieldTypeTelemetry != null) {
      fieldTypeTelemetry.close();
      fieldTypeTelemetry = null;
    }
    if (connectedTelemetry != null) {
      connectedTelemetry.close();
      customCalibrationTelemetry.close();
      statusTelemetry.close();
      connectedTelemetry = null;
      customCalibrationTelemetry = null;
      statusTelemetry = null;
    }
    connectedLogTelemetry = null;
    customCalibrationLogTelemetry = null;
    statusLogTelemetry = null;
  }

  /**
   * Returns the camera NetworkTables name.
   *
   * @return Camera NetworkTables name.
   */
  public String getName() {
    return name;
  }

  /**
   * Returns the camera protocol version, or 0 if unknown.
   *
   * @return Camera protocol version.
   */
  public int getProtocolVersion() {
    return (int) protocolVersionSubscriber.get();
  }

  // ---- Results ----

  /**
   * Returns the latest decoded results envelope, caching until a new frame arrives.
   *
   * @return Latest decoded results.
   */
  public LimelightResults getLatestResults() {
    warnIfProtocolNewer();
    TimestampedRaw raw = resultsSubscriber.getAtomic();
    if (raw.timestamp != lastDecodedTimestamp && raw.value.length > 0) {
      latestResults = decodeFrame(raw.value, raw.timestamp);
      lastDecodedTimestamp = raw.timestamp;
    }
    publishHealthTelemetry();
    return latestResults;
  }

  private void warnIfProtocolNewer() {
    long version = protocolVersionSubscriber.get();
    if (version > SUPPORTED_PROTOCOL_VERSION && !protocolWarningPrinted) {
      protocolWarningPrinted = true;
      reportWarning(
          "Limelight - "
              + name
              + ": camera protocol version "
              + version
              + " is newer than this library supports ("
              + SUPPORTED_PROTOCOL_VERSION
              + "). Update the Limelight library. Results may be missing or wrong.");
    }
  }

  /**
   * Decodes raw MessagePack bytes without a receive timestamp (errors are reported in {@link
   * LimelightResults#error}).
   *
   * @param envelope Raw MessagePack results payload.
   * @return Decoded results.
   */
  public static LimelightResults decode(byte[] envelope) {
    return decodeToBuilder(envelope).build();
  }

  /**
   * Decodes raw MessagePack bytes with its NetworkTables receive timestamp.
   *
   * @param envelope Raw MessagePack results payload
   * @param receiveTimestampNanos NetworkTables receive time in nanoseconds
   * @return Decoded results
   */
  public static LimelightResults decode(byte[] envelope, long receiveTimestampNanos) {
    LimelightResults.Builder builder = decodeToBuilder(envelope);
    builder.receiveTimestampSeconds = receiveTimestampNanos / NT_TICKS_PER_SECOND;
    return builder.build();
  }

  // Every decoder failure, including index and cast errors, becomes results.error.
  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  private static LimelightResults.Builder decodeToBuilder(byte[] envelope) {
    LimelightResults.Builder builder = new LimelightResults.Builder();
    long start = System.nanoTime();
    try {
      ResultsDecoder.decodeResults(new MsgPackReader(envelope), builder);
    } catch (RuntimeException e) {
      builder = new LimelightResults.Builder();
      builder.error = "llmsgpack decode error: " + e.getMessage();
    }
    builder.parseLatencyMillis = (System.nanoTime() - start) / 1.0e6;
    return builder;
  }

  private static LimelightResults decodeFrame(byte[] envelope, long receiveTimestampNanos) {
    LimelightResults.Builder builder = decodeToBuilder(envelope);
    builder.receiveTimestampSeconds = receiveTimestampNanos / NT_TICKS_PER_SECOND;
    builder.fromLiveSubscriber = true;
    return builder.build();
  }

  /**
   * Returns the current camera health status.
   *
   * @return Camera health status.
   */
  public Status getStatus() {
    getLatestResults();
    return computeStatus();
  }

  private Status computeStatus() {
    if (latestResults.receiveTimestampSeconds == 0) {
      return Status.NO_DATA;
    }
    if (latestResults.getAgeSeconds() > staleFrameSeconds) {
      return Status.STALE;
    }
    if (!latestResults.error.isEmpty()) {
      return Status.DECODE_ERROR;
    }
    return Status.OK;
  }

  /**
   * Returns true if the camera has sent a fresh frame within the stale threshold.
   *
   * @return True if connected.
   */
  public boolean isConnected() {
    Status status = getStatus();
    return status == Status.OK || status == Status.DECODE_ERROR;
  }

  /** Closes NetworkTables subscriptions, publishers, and telemetry topics. */
  @Override
  public void close() {
    resultsSubscriber.close();
    protocolVersionSubscriber.close();
    pipelinePublisher.close();
    codePipelinePublisher.close();
    codePipelineEnablePublisher.close();
    priorityIdPublisher.close();
    ledModePublisher.close();
    cropPublisher.close();
    keystonePublisher.close();
    fiducialOffsetPublisher.close();
    robotOrientationPublisher.close();
    ignoreSharedOrientationPublisher.close();
    imuModePublisher.close();
    imuAssistAlphaPublisher.close();
    throttlePublisher.close();
    fiducialIdFiltersPublisher.close();
    fiducialDownscalePublisher.close();
    cameraPosePublisher.close();
    llrobotPublisher.close();
    rewindEnablePublisher.close();
    snapshotEntry.close();
    resetCounterEntry.close();
    captureRewindEntry.close();
    unpublishTelemetry();
    telemetryMode = TelemetryMode.OFF;
    telemetryLog = null;
  }

  /**
   * Returns true if connected with a fresh frame and at least one valid target.
   *
   * @return True if a valid target is present.
   */
  public boolean hasTarget() {
    LimelightResults results = getLatestResults();
    return computeStatus() == Status.OK && results.valid;
  }

  /**
   * Returns horizontal offset from crosshair to primary target in degrees.
   *
   * @return Horizontal offset in degrees.
   */
  public double getTXDegrees() {
    return getLatestResults().txDegrees;
  }

  /**
   * Returns vertical offset from crosshair to primary target in degrees.
   *
   * @return Vertical offset in degrees.
   */
  public double getTYDegrees() {
    return getLatestResults().tyDegrees;
  }

  /**
   * Returns horizontal offset from principal pixel to primary target in degrees.
   *
   * @return Horizontal offset in degrees.
   */
  public double getTXDegreesNoCrosshair() {
    return getLatestResults().txDegreesNoCrosshair;
  }

  /**
   * Returns vertical offset from principal pixel to primary target in degrees.
   *
   * @return Vertical offset in degrees.
   */
  public double getTYDegreesNoCrosshair() {
    return getLatestResults().tyDegreesNoCrosshair;
  }

  /**
   * Returns primary target area as a percentage of the image (0-100).
   *
   * @return Target area percentage.
   */
  public double getTargetAreaPercent() {
    return getLatestResults().targetAreaPercent;
  }

  /**
   * Returns 3D distance from camera to primary fiducial target in meters, or 0.
   *
   * @return Distance in meters.
   */
  public double getTargetDistanceMeters() {
    return getLatestResults().targetDistanceMeters;
  }

  /**
   * Returns the primary AprilTag ID, or -1 if none.
   *
   * @return Primary AprilTag ID.
   */
  public int getPrimaryTagId() {
    return getLatestResults().getPrimaryTagId();
  }

  /**
   * Returns the total number of detected targets in the latest frame.
   *
   * @return Detected target count.
   */
  public int getTargetCount() {
    return getLatestResults().getTargetCount();
  }

  /**
   * Returns the active pipeline index (0-9), or -1 before the first frame.
   *
   * @return Active pipeline index.
   */
  public int getCurrentPipelineIndex() {
    double index = getLatestResults().pipelineIndex;
    return Double.isFinite(index) ? (int) index : 0;
  }

  /**
   * Returns the active pipeline type string (e.g. "pipe_fiducial").
   *
   * @return Active pipeline type string.
   */
  public String getCurrentPipelineType() {
    return getLatestResults().pipelineType;
  }

  /**
   * Returns targeting/pipeline latency in milliseconds.
   *
   * @return Targeting latency in milliseconds.
   */
  public double getTargetingLatencyMillis() {
    return getLatestResults().targetingLatencyMillis;
  }

  /**
   * Returns capture latency in milliseconds.
   *
   * @return Capture latency in milliseconds.
   */
  public double getCaptureLatencyMillis() {
    return getLatestResults().captureLatencyMillis;
  }

  /**
   * Returns IMU state from the latest frame.
   *
   * @return Latest IMU state.
   */
  public IMUData getIMUData() {
    return getLatestResults().imu;
  }

  /**
   * Returns camera frame rate in frames per second.
   *
   * @return Frames per second.
   */
  public double getFPS() {
    return getLatestResults().hardware.fps;
  }

  /**
   * Returns hardware/system telemetry from the latest frame.
   *
   * @return Latest hardware telemetry.
   */
  public HardwareData getHardwareData() {
    return getLatestResults().hardware;
  }

  /**
   * Returns active camera intrinsics scaled to the processing resolution.
   *
   * @return Active camera intrinsics.
   */
  public CameraIntrinsics getCameraIntrinsics() {
    return getLatestResults().intrinsics;
  }

  /**
   * Returns true if the camera is using a custom uploaded calibration.
   *
   * @return True if using custom calibration.
   */
  public boolean isUsingCustomCalibration() {
    return getLatestResults().intrinsics.customCalibration;
  }

  /**
   * Returns data published by a Python SnapScript via llpython.
   *
   * @return Python script output array.
   */
  public double[] getPythonScriptData() {
    return getLatestResults().pythonOutput.clone();
  }

  // ---- Pose Estimates ----

  static double[] poseArray(LimelightResults results, PoseEstimateType type) {
    return switch (type) {
      case MT1_WPIBLUE -> results.robotPoseMT1WpiBlue;
      case MT1_WPIRED -> results.robotPoseMT1WpiRed;
      case MT1_CENTERED -> results.robotPoseMT1;
      case MT2_WPIBLUE -> results.robotPoseMT2WpiBlue;
      case MT2_WPIRED -> results.robotPoseMT2WpiRed;
      case MT2_CENTERED -> results.robotPoseMT2;
    };
  }

  private static double[] reportedStdDevs(LimelightResults results, PoseEstimateType type) {
    return switch (type) {
      case MT1_WPIBLUE, MT1_WPIRED, MT1_CENTERED -> results.stdDevsMT1;
      case MT2_WPIBLUE, MT2_WPIRED, MT2_CENTERED -> results.stdDevsMT2;
    };
  }

  static boolean usesMT2(PoseEstimateType type) {
    return switch (type) {
      case MT1_WPIBLUE, MT1_WPIRED, MT1_CENTERED -> false;
      case MT2_WPIBLUE, MT2_WPIRED, MT2_CENTERED -> true;
    };
  }

  private PoseEstimateConfig configFor(PoseEstimateType type) {
    return usesMT2(type) ? megaTag2Config : megaTag1Config;
  }

  /**
   * Returns the pose estimate of the given type from the newest frame. This getter can return the
   * same frame more than once; prefer {@link #readAcceptedPoseEstimates(PoseEstimateType)} for
   * pose-estimator fusion.
   *
   * @param type Pose estimate type.
   * @return Filtered pose estimate.
   */
  public PoseEstimate getPoseEstimate(PoseEstimateType type) {
    return getPoseEstimate(type, getLatestResults());
  }

  /**
   * Builds and filters a pose estimate of the given type from one results envelope.
   *
   * @param type Pose estimate type.
   * @param results Decoded results envelope.
   * @return Filtered pose estimate.
   */
  public PoseEstimate getPoseEstimate(PoseEstimateType type, LimelightResults results) {
    PoseEstimate.Builder builder = new PoseEstimate.Builder();
    if (type != null) {
      builder.type = type;
    }
    if (results == null || type == null) {
      builder.rejectionFlags = PoseEstimateConfig.REJECT_MISSING_POSE;
      return builder.build();
    }
    builder.frameIndex = results.frameIndex;
    builder.latencyMillis = results.captureLatencyMillis + results.targetingLatencyMillis;
    builder.timestampSeconds = results.receiveTimestampSeconds - (builder.latencyMillis / 1000.0);
    builder.reportedTagCount = results.reportedTagCount;
    builder.fieldedTagCount = countFieldedFiducials(results.fiducialTargets);
    builder.tagSpanMeters = results.tagSpanMeters;
    builder.avgTagDistanceMeters = results.avgTagDistanceMeters;
    builder.avgTagAreaPercent = results.avgTagAreaPercent;
    builder.reportedStdDevs = reportedStdDevs(results, type);
    builder.rawFiducials = results.fiducialTargets;

    if (!results.error.isEmpty()) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_DECODE_ERROR;
    }
    if (results.receiveTimestampSeconds <= 0
        || builder.timestampSeconds <= 0
        || results.captureLatencyMillis < 0
        || results.targetingLatencyMillis < 0) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_NO_TIMESTAMP;
    }
    if (results.fromLiveSubscriber
        && results.receiveTimestampSeconds > 0
        && results.getAgeSeconds() > staleFrameSeconds) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_STALE;
    }
    if (builder.fieldedTagCount == 0 && builder.rawFiducials.length > 0) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_NO_FIELDED_TAGS;
    }

    // A missing pose array or the all-zero sentinel means no estimate.
    double[] poseArray = poseArray(results, type);
    if (poseArray.length < 6
        || poseArray[0] == 0
            && poseArray[1] == 0
            && poseArray[2] == 0
            && poseArray[3] == 0
            && poseArray[4] == 0
            && poseArray[5] == 0) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_MISSING_POSE;
      PoseEstimate estimate = builder.build();
      publishPoseTelemetry(estimate, results);
      return estimate;
    }

    builder.pose = toPose2d(poseArray);
    PoseEstimateConfig config = configFor(type);
    config.applyTo(builder);

    if (hasNonfiniteData(builder)) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_NONFINITE;
    }
    if (builder.fieldedTagCount > 0 && builder.avgTagDistanceMeters <= 0) {
      builder.rejectionFlags |= PoseEstimateConfig.REJECT_BAD_METADATA;
    }
    PoseEstimate estimate = builder.build();
    publishPoseTelemetry(estimate, results);
    return estimate;
  }

  // ---- Queue reads ----

  /**
   * Consumes and returns all buffered frames since the last queue read (oldest first).
   *
   * @return Decoded frames in arrival order.
   */
  public LimelightResults[] readResultsQueue() {
    warnIfProtocolNewer();
    TimestampedRaw[] frames = resultsSubscriber.readQueue();
    LimelightResults[] out = new LimelightResults[frames.length];
    int count = 0;
    for (TimestampedRaw frame : frames) {
      if (frame.value.length == 0) {
        continue;
      }
      LimelightResults results = decodeFrame(frame.value, frame.timestamp);
      out[count++] = results;
      latestResults = results;
      lastDecodedTimestamp = frame.timestamp;
    }
    if (count != out.length) {
      out = Arrays.copyOf(out, count);
    }
    publishHealthTelemetry();
    return out;
  }

  /**
   * Consumes the frame queue and returns one pose estimate per frame (oldest first).
   *
   * @param type Pose estimate type.
   * @return Pose estimates in arrival order.
   */
  public PoseEstimate[] readPoseEstimateQueue(PoseEstimateType type) {
    if (type == null) {
      return new PoseEstimate[0];
    }
    LimelightResults[] frames = readResultsQueue();
    PoseEstimate[] out = new PoseEstimate[frames.length];
    for (int i = 0; i < frames.length; i++) {
      out[i] = getPoseEstimate(type, frames[i]);
      countPoseEstimate(out[i]);
    }
    return out;
  }

  /**
   * Consumes the frame queue and returns only accepted pose estimates (oldest first).
   *
   * @param type Pose estimate type.
   * @return Accepted pose estimates in arrival order.
   */
  public PoseEstimate[] readAcceptedPoseEstimates(PoseEstimateType type) {
    PoseEstimate[] all = readPoseEstimateQueue(type);
    int count = 0;
    for (PoseEstimate estimate : all) {
      if (estimate.isValid()) {
        all[count++] = estimate;
      }
    }
    return count == all.length ? all : Arrays.copyOf(all, count);
  }

  /**
   * Returns the newest raw envelope and receive timestamp in nanoseconds without consuming the
   * queue.
   *
   * @return Latest raw frame.
   */
  public TimestampedRaw getLatestRawFrame() {
    warnIfProtocolNewer();
    return resultsSubscriber.getAtomic();
  }

  /**
   * Consumes and returns all buffered raw envelopes without decoding.
   *
   * @return Buffered raw frames in arrival order.
   */
  public TimestampedRaw[] readRawFrameQueue() {
    warnIfProtocolNewer();
    return resultsSubscriber.readQueue();
  }

  /**
   * Returns the 3D robot pose for the given estimate type.
   *
   * @param type Pose estimate type.
   * @return 3D robot pose.
   */
  public Pose3d getRobotPose(PoseEstimateType type) {
    return getLatestResults().getRobotPose(type);
  }

  /**
   * Returns the camera pose in robot space.
   *
   * @return Camera pose in robot space.
   */
  public Pose3d getCameraPoseRobotSpace() {
    return toPose3d(getLatestResults().cameraPoseRobotSpace);
  }

  private static int countFieldedFiducials(FiducialTarget[] fiducials) {
    int count = 0;
    for (FiducialTarget fiducial : fiducials) {
      if (fiducial.fielded) {
        count++;
      }
    }
    return count;
  }

  private static boolean hasNonfiniteData(PoseEstimate.Builder estimate) {
    if (!(Double.isFinite(estimate.pose.getX())
        && Double.isFinite(estimate.pose.getY())
        && Double.isFinite(estimate.pose.getRotation().getRadians())
        && Double.isFinite(estimate.timestampSeconds)
        && Double.isFinite(estimate.latencyMillis)
        && Double.isFinite(estimate.avgTagDistanceMeters)
        && Double.isFinite(estimate.avgTagAreaPercent)
        && isUsableStdDev(estimate.stdDevs.get(0))
        && isUsableStdDev(estimate.stdDevs.get(1))
        && isUsableStdDev(estimate.stdDevs.get(2)))) {
      return true;
    }
    for (FiducialTarget fiducial : estimate.rawFiducials) {
      if (fiducial.fielded && !Double.isFinite(fiducial.ambiguity)) {
        return true;
      }
    }
    return false;
  }

  private static boolean isUsableStdDev(double value) {
    return Double.isFinite(value) && value > 0;
  }

  private DataLog resolveDataLog() {
    if (telemetryLog != null) {
      return telemetryLog;
    }
    return DataLogManager.getLogDir().isEmpty() ? null : DataLogManager.getLog();
  }

  private void publishPoseTelemetry(PoseEstimate estimate, LimelightResults results) {
    if (telemetryMode == TelemetryMode.OFF) {
      return;
    }
    if (results.fromLiveSubscriber
        && (results.receiveTimestampSeconds == 0
            || results.getAgeSeconds() > staleFrameSeconds
            || !results.error.isEmpty())) {
      publishHealthTelemetry();
      return;
    }
    int i = estimate.type.ordinal();
    if (poseTelemetry[i] == null) {
      if (telemetryMode == TelemetryMode.LOG_AND_BROADCAST) {
        NetworkTable fieldTable = sharedFieldTable();
        if (fieldTypeTelemetry == null) {
          fieldTypeTelemetry = fieldTable.getStringTopic(".type").publish();
          fieldTypeTelemetry.set("Field2d");
        }
        poseTelemetry[i] = new PoseTelemetry(telemetryTable, fieldTable, name, estimate.type);
      } else {
        DataLog log = resolveDataLog();
        if (log == null) {
          return;
        }
        poseTelemetry[i] = new PoseTelemetry(log, name, estimate.type);
      }
    }
    poseTelemetry[i].publish(estimate, results.cameraPoseRobotSpace);
  }

  private void countPoseEstimate(PoseEstimate estimate) {
    if (telemetryMode == TelemetryMode.OFF) {
      return;
    }
    if (poseCountsTelemetry == null) {
      if (telemetryMode == TelemetryMode.LOG_AND_BROADCAST) {
        poseCountsTelemetry = new PoseCountsTelemetry(telemetryTable);
      } else {
        DataLog log = resolveDataLog();
        if (log == null) {
          return;
        }
        poseCountsTelemetry = new PoseCountsTelemetry(log, name);
      }
    }
    poseCountsTelemetry.count(estimate);
  }

  private void publishHealthTelemetry() {
    if (telemetryMode == TelemetryMode.OFF) {
      return;
    }
    Status status = computeStatus();
    boolean connected = status == Status.OK || status == Status.DECODE_ERROR;
    if (telemetryMode == TelemetryMode.LOG_AND_BROADCAST) {
      if (connectedTelemetry == null) {
        connectedTelemetry = telemetryTable.getBooleanTopic("connected").publish();
        customCalibrationTelemetry = telemetryTable.getBooleanTopic("customCalibration").publish();
        statusTelemetry = telemetryTable.getStringTopic("status").publish();
      }
      connectedTelemetry.set(connected);
      customCalibrationTelemetry.set(latestResults.intrinsics.customCalibration);
      statusTelemetry.set(status.toString());
    } else {
      if (connectedLogTelemetry == null) {
        DataLog log = resolveDataLog();
        if (log == null) {
          return;
        }
        String prefix = "/" + TELEMETRY_TABLE + "/" + name + "/";
        connectedLogTelemetry = new BooleanLogEntry(log, prefix + "connected");
        customCalibrationLogTelemetry = new BooleanLogEntry(log, prefix + "customCalibration");
        statusLogTelemetry = new StringLogEntry(log, prefix + "status");
      }
      connectedLogTelemetry.update(connected);
      customCalibrationLogTelemetry.update(latestResults.intrinsics.customCalibration);
      statusLogTelemetry.update(status.toString());
    }
    if (status != Status.OK) {
      for (PoseTelemetry telemetry : poseTelemetry) {
        if (telemetry != null) {
          telemetry.clear();
        }
      }
    }
  }

  private static NetworkTable sharedFieldTable() {
    return NetworkTableInstance.getDefault().getTable(TELEMETRY_TABLE + "/Field");
  }

  static double[] fieldPose(Pose2d pose) {
    return new double[] {pose.getX(), pose.getY(), pose.getRotation().getDegrees()};
  }

  // ---- Control ----

  private static synchronized StringPublisher getSharedMapPublisher() {
    if (sharedMapPublisher == null || !sharedMapPublisher.isValid()) {
      sharedMapPublisher =
          NetworkTableInstance.getDefault()
              .getTable("limelightshared")
              .getStringTopic("map_set")
              .publish();
    }
    return sharedMapPublisher;
  }

  private static synchronized DoubleArrayPublisher getSharedOrientationPublisher() {
    if (sharedOrientationPublisher == null || !sharedOrientationPublisher.isValid()) {
      sharedOrientationPublisher =
          NetworkTableInstance.getDefault()
              .getTable("limelightshared")
              .getDoubleArrayTopic("robot_orientation_set")
              .publish();
    }
    return sharedOrientationPublisher;
  }

  /**
   * Switches to the given pipeline index (0-9).
   *
   * @param pipelineIndex Pipeline index (0-9).
   */
  public void setPipelineIndex(int pipelineIndex) {
    pipelinePublisher.set(Math.clamp(pipelineIndex, 0, 9));
  }

  /**
   * Publishes and enables a pipeline configuration override and flushes NetworkTables.
   *
   * @param config Pipeline configuration override.
   */
  public void setPipelineConfigurationOverride(PipelineConfiguration config) {
    setPipelineConfigurationOverride(config, true);
  }

  /**
   * Publishes a pipeline configuration override, sets its enable state, and flushes NetworkTables.
   *
   * @param config Pipeline configuration override.
   * @param enable Whether to enable the override immediately.
   */
  public void setPipelineConfigurationOverride(PipelineConfiguration config, boolean enable) {
    if (config == null || !config.isValid()) {
      reportWarning("Limelight - ignoring invalid pipeline configuration override");
      return;
    }
    codePipelinePublisher.set(config.contents);
    setUsePipelineConfigurationOverride(enable);
    flushNT();
  }

  /** Clears the pipeline configuration override and flushes NetworkTables. */
  public void clearPipelineConfigurationOverride() {
    codePipelinePublisher.set("");
    setUsePipelineConfigurationOverride(false);
    flushNT();
  }

  /**
   * Enables or disables the published pipeline configuration override.
   *
   * @param use True to enable the override.
   */
  public void setUsePipelineConfigurationOverride(boolean use) {
    codePipelineEnablePublisher.set(use ? 1 : 0);
  }

  /**
   * Returns true if the camera reports the pipeline override is active.
   *
   * @return True if pipeline override is active.
   */
  public boolean isPipelineConfigurationOverrideEnabled() {
    return getLatestResults().pipelineConfigurationOverrideActive;
  }

  /**
   * Returns the pipeline configuration override state from the latest frame.
   *
   * @return Pipeline override state.
   */
  public PipelineConfigurationOverrideState getPipelineConfigurationOverrideState() {
    return getLatestResults().pipelineConfigurationOverrideState;
  }

  /**
   * Returns true if the camera is localizing with the shared field map.
   *
   * @return True if shared field map is active.
   */
  public boolean isSharedMapActive() {
    return getLatestResults().sharedMapActive;
  }

  /**
   * Returns the shared field map state from the latest frame.
   *
   * @return Shared field map state.
   */
  public SharedMapState getSharedMapState() {
    return getLatestResults().sharedMapState;
  }

  /**
   * Publishes a shared field map for all cameras and flushes NetworkTables.
   *
   * @param fieldMap Field map to publish.
   */
  public static void setSharedMap(FieldMap fieldMap) {
    if (fieldMap == null || !fieldMap.isValid()) {
      reportWarning("Limelight - ignoring invalid shared field map");
      return;
    }
    getSharedMapPublisher().set(fieldMap.contents);
    flushNT();
  }

  /** Clears the shared field map and flushes NetworkTables. */
  public static void clearSharedMap() {
    getSharedMapPublisher().set("");
    flushNT();
  }

  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  static Path deployPath(String deployRelativePath, String extension, String what) {
    String name =
        deployRelativePath.toLowerCase(java.util.Locale.ROOT).endsWith(extension)
            ? deployRelativePath
            : deployRelativePath + extension;
    try {
      Path relative = Path.of(name);
      if (relative.isAbsolute()) {
        reportWarning(
            "Limelight - " + what + " path must be relative to the deploy directory: " + name);
        return null;
      }
      return Filesystem.getDeployDirectory().toPath().resolve(relative);
    } catch (Exception e) {
      reportWarning("Limelight - could not resolve the deploy directory: " + e);
      return null;
    }
  }

  static boolean isFileTooLarge(Path path, long maxBytes) {
    try {
      return path != null && Files.isRegularFile(path) && Files.size(path) > maxBytes;
    } catch (java.io.IOException e) {
      return false;
    }
  }

  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  static String readFileForNT(Path path, String what) {
    if (path == null) {
      return null;
    }
    try {
      return Files.readString(path, StandardCharsets.UTF_8);
    } catch (Exception e) {
      reportWarning("Limelight - could not read " + what + " file " + path + ": " + e);
      return null;
    }
  }

  /**
   * Sets the priority AprilTag ID for targeting.
   *
   * @param id Priority AprilTag ID, or -1 to clear.
   */
  public void setPriorityTagIdOverride(int id) {
    priorityIdPublisher.set(Math.max(-1, id));
  }

  /** Clears the priority AprilTag ID override. */
  public void clearPriorityTagIdOverride() {
    priorityIdPublisher.set(-1);
  }

  /**
   * Sets the LED mode.
   *
   * @param mode LED mode.
   */
  public void setLEDMode(LEDMode mode) {
    if (mode == null) {
      return;
    }
    ledModePublisher.set(mode.ntValue);
  }

  /**
   * Sets the normalized crop window (-1 to 1 on each axis).
   *
   * @param cropXMin Minimum normalized X.
   * @param cropXMax Maximum normalized X.
   * @param cropYMin Minimum normalized Y.
   * @param cropYMax Maximum normalized Y.
   */
  public void setCropWindowOverride(
      double cropXMin, double cropXMax, double cropYMin, double cropYMax) {
    double xMin = Math.clamp(Math.min(cropXMin, cropXMax), -1.0, 1.0);
    double xMax = Math.clamp(Math.max(cropXMin, cropXMax), -1.0, 1.0);
    double yMin = Math.clamp(Math.min(cropYMin, cropYMax), -1.0, 1.0);
    double yMax = Math.clamp(Math.max(cropYMin, cropYMax), -1.0, 1.0);
    cropPublisher.set(new double[] {xMin, xMax, yMin, yMax});
  }

  /** Clears the crop window override. */
  public void clearCropWindowOverride() {
    cropPublisher.set(new double[] {-1, 1, -1, 1});
  }

  /**
   * Sets horizontal and vertical crop keystone (-0.95 to 0.95).
   *
   * @param horizontal Horizontal keystone.
   * @param vertical Vertical keystone.
   */
  public void setKeystoneOverride(double horizontal, double vertical) {
    keystonePublisher.set(
        new double[] {Math.clamp(horizontal, -0.95, 0.95), Math.clamp(vertical, -0.95, 0.95)});
  }

  /** Clears the keystone override. */
  public void clearKeystoneOverride() {
    keystonePublisher.set(new double[] {0, 0});
  }

  /**
   * Sets the 3D targeting point offset in target space (meters).
   *
   * @param forward Forward offset in meters.
   * @param left Left offset in meters.
   * @param up Up offset in meters.
   */
  public void setFiducial3DOffsetOverride(double forward, double left, double up) {
    fiducialOffsetPublisher.set(new double[] {forward, left, up});
  }

  /**
   * Sets the 3D targeting point offset in target space.
   *
   * @param offset 3D offset in target space.
   */
  public void setFiducial3DOffsetOverride(Translation3d offset) {
    if (offset == null) {
      return;
    }
    setFiducial3DOffsetOverride(offset.getX(), offset.getY(), offset.getZ());
  }

  /** Clears the fiducial 3D offset override. */
  public void clearFiducial3DOffsetOverride() {
    fiducialOffsetPublisher.set(new double[] {0, 0, 0});
  }

  /**
   * Sets this camera individual robot yaw (degrees) for MegaTag2 and opts out of shared
   * orientation.
   *
   * @param yawDegrees Robot yaw in degrees.
   * @param flush True to flush NetworkTables immediately.
   */
  public void setRobotOrientation(double yawDegrees, boolean flush) {
    setRobotOrientation(yawDegrees, 0, 0, 0, 0, 0, flush);
  }

  /**
   * Sets this camera individual full robot orientation (deg, deg/s) for MegaTag2 and opts out of
   * shared orientation.
   *
   * @param yaw Yaw in degrees.
   * @param yawRate Yaw rate in degrees per second.
   * @param pitch Pitch in degrees.
   * @param pitchRate Pitch rate in degrees per second.
   * @param roll Roll in degrees.
   * @param rollRate Roll rate in degrees per second.
   * @param flush True to flush NetworkTables immediately.
   */
  public void setRobotOrientation(
      double yaw,
      double yawRate,
      double pitch,
      double pitchRate,
      double roll,
      double rollRate,
      boolean flush) {
    setUseSharedOrientation(false);
    robotOrientationPublisher.set(new double[] {yaw, yawRate, pitch, pitchRate, roll, rollRate});
    if (flush) {
      flushNT();
    }
  }

  /**
   * Sets whether this camera follows {@link #setSharedRobotOrientation(double)}.
   *
   * @param useShared True to follow shared orientation.
   */
  public void setUseSharedOrientation(boolean useShared) {
    ignoreSharedOrientationPublisher.set(useShared ? 0 : 1);
  }

  /**
   * Publishes field-space robot yaw (degrees) for MegaTag2 on the shared table and flushes
   * NetworkTables.
   *
   * @param yawDegrees Robot yaw in degrees.
   */
  public static void setSharedRobotOrientation(double yawDegrees) {
    setSharedRobotOrientation(yawDegrees, 0, 0, 0, 0, 0);
  }

  /**
   * Publishes field-space robot heading for MegaTag2 on the shared table and flushes NetworkTables.
   *
   * @param yaw Robot heading.
   */
  public static void setSharedRobotOrientation(Rotation2d yaw) {
    if (yaw == null) {
      return;
    }
    setSharedRobotOrientation(yaw.getDegrees(), 0, 0, 0, 0, 0);
  }

  /**
   * Publishes full robot orientation (deg, deg/s) for MegaTag2 on the shared table and flushes
   * NetworkTables.
   *
   * @param yaw Yaw in degrees.
   * @param yawRate Yaw rate in degrees per second.
   * @param pitch Pitch in degrees.
   * @param pitchRate Pitch rate in degrees per second.
   * @param roll Roll in degrees.
   * @param rollRate Roll rate in degrees per second.
   */
  public static void setSharedRobotOrientation(
      double yaw, double yawRate, double pitch, double pitchRate, double roll, double rollRate) {
    getSharedOrientationPublisher()
        .set(new double[] {yaw, yawRate, pitch, pitchRate, roll, rollRate});
    flushNT();
  }

  /**
   * Configures the robot-yaw source for MegaTag2 localization.
   *
   * @param mode IMU mode.
   */
  public void setIMUMode(IMUMode mode) {
    if (mode == null || mode == IMUMode.UNKNOWN) {
      return;
    }
    imuModePublisher.set(mode.ntValue);
  }

  /**
   * Configures the complementary filter alpha for IMU assist modes.
   *
   * @param alpha Complementary filter alpha (0.0001 to 1).
   */
  public void setIMUAssistAlpha(double alpha) {
    imuAssistAlphaPublisher.set(Math.clamp(alpha, 0.0001, 1.0));
  }

  /**
   * Sets the number of frames to skip between processed frames.
   *
   * @param throttle Frames to skip (0 disables).
   */
  public void setThrottle(int throttle) {
    throttlePublisher.set(Math.max(0, throttle));
  }

  /**
   * Overrides the valid AprilTag IDs used for localization.
   *
   * @param validIDs Allowed AprilTag IDs.
   */
  public void setFiducialIdFiltersOverride(int[] validIDs) {
    if (validIDs == null) {
      return;
    }
    int count = 0;
    for (int id : validIDs) {
      if (id >= 0) {
        count++;
      }
    }
    double[] validIDsDouble = new double[count];
    int out = 0;
    for (int id : validIDs) {
      if (id >= 0) {
        validIDsDouble[out++] = id;
      }
    }
    fiducialIdFiltersPublisher.set(validIDsDouble);
  }

  /** Clears the AprilTag ID filter override. */
  public void clearFiducialIdFiltersOverride() {
    fiducialIdFiltersPublisher.set(new double[0]);
  }

  /**
   * Overrides the AprilTag detector downscaling factor.
   *
   * @param downscale Downscaling factor override.
   */
  public void setFiducialDownscalingOverride(DownscaleOverride downscale) {
    if (downscale == null) {
      return;
    }
    fiducialDownscalePublisher.set(downscale.ntValue);
  }

  /** Clears the AprilTag downscaling override. */
  public void clearFiducialDownscalingOverride() {
    setFiducialDownscalingOverride(DownscaleOverride.PIPELINE_CONTROL);
  }

  /**
   * Overrides the camera pose in robot space (meters, degrees). All zeros clears the override.
   *
   * @param forward Forward offset in meters.
   * @param left Left offset in meters.
   * @param up Up offset in meters.
   * @param roll Roll in degrees.
   * @param pitch Pitch in degrees.
   * @param yaw Yaw in degrees.
   * @param flush True to flush NetworkTables immediately.
   */
  public void setCameraPoseRobotSpaceOverride(
      double forward,
      double left,
      double up,
      double roll,
      double pitch,
      double yaw,
      boolean flush) {
    cameraPosePublisher.set(new double[] {forward, left, up, roll, pitch, yaw});
    if (flush) {
      flushNT();
    }
  }

  /**
   * Overrides the camera pose in robot space. All zeros clears the override.
   *
   * @param cameraPoseRobotSpace Camera pose in robot space.
   * @param flush True to flush NetworkTables immediately.
   */
  public void setCameraPoseRobotSpaceOverride(Pose3d cameraPoseRobotSpace, boolean flush) {
    if (cameraPoseRobotSpace == null) {
      return;
    }
    setCameraPoseRobotSpaceOverride(
        cameraPoseRobotSpace.getX(),
        cameraPoseRobotSpace.getY(),
        cameraPoseRobotSpace.getZ(),
        Math.toDegrees(cameraPoseRobotSpace.getRotation().getX()),
        Math.toDegrees(cameraPoseRobotSpace.getRotation().getY()),
        Math.toDegrees(cameraPoseRobotSpace.getRotation().getZ()),
        flush);
  }

  /** Clears the camera pose override and flushes NetworkTables. */
  public void clearCameraPoseRobotSpaceOverride() {
    cameraPosePublisher.set(new double[] {0, 0, 0, 0, 0, 0});
    flushNT();
  }

  /**
   * Sends numeric data to a running Python SnapScript via llrobot.
   *
   * @param outgoingPythonData Numeric values to send.
   */
  public void setPythonScriptData(double[] outgoingPythonData) {
    if (outgoingPythonData == null) {
      return;
    }
    llrobotPublisher.set(outgoingPythonData);
  }

  /** Triggers a rate-limited snapshot capture. */
  public void triggerSnapshot() {
    snapshotEntry.set(snapshotEntry.get() + 1);
  }

  /** Resets the object counter of a counter pipeline to zero. */
  public void resetCounter() {
    resetCounterEntry.set(resetCounterEntry.get() + 1);
  }

  /**
   * Enables or pauses rewind buffer recording.
   *
   * @param enabled True to enable recording.
   */
  public void setRewindEnabled(boolean enabled) {
    rewindEnablePublisher.set(enabled ? 1 : 0);
  }

  /**
   * Triggers a rewind capture of up to 165 seconds.
   *
   * @param durationSeconds Capture duration in seconds (clamped to 1-165).
   */
  public void triggerRewindCapture(double durationSeconds) {
    double[] current = captureRewindEntry.get();
    double counter = current.length > 0 ? current[0] : 0;
    captureRewindEntry.set(new double[] {counter + 1, Math.clamp(durationSeconds, 1.0, 165.0)});
  }

  static void reportWarning(String message) {
    DriverStationErrors.reportWarning(message, false);
  }

  /** Flushes the default NetworkTables instance immediately. */
  public static void flushNT() {
    NetworkTableInstance.getDefault().flush();
  }

  // ---- Geometry utilities ----

  /**
   * Converts a 6-element [x, y, z, roll, pitch, yaw] array (meters, degrees) to a Pose3d.
   *
   * @param inData 6-element pose array (meters, degrees).
   * @return Equivalent Pose3d, or origin pose if null or short.
   */
  public static Pose3d toPose3d(double[] inData) {
    if (inData == null || inData.length < 6) {
      return new Pose3d();
    }
    return new Pose3d(
        new Translation3d(inData[0], inData[1], inData[2]),
        new Rotation3d(
            Math.toRadians(inData[3]), Math.toRadians(inData[4]), Math.toRadians(inData[5])));
  }

  /**
   * Converts a 6-element [x, y, z, roll, pitch, yaw] array (meters, degrees) to a Pose2d.
   *
   * @param inData 6-element pose array (meters, degrees).
   * @return Equivalent Pose2d, or origin pose if null or short.
   */
  public static Pose2d toPose2d(double[] inData) {
    if (inData == null || inData.length < 6) {
      return new Pose2d();
    }
    return new Pose2d(
        new Translation2d(inData[0], inData[1]), new Rotation2d(Math.toRadians(inData[5])));
  }
}
