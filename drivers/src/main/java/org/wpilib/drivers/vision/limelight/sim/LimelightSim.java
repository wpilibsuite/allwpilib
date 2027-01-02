// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.Random;
import org.wpilib.drivers.vision.limelight.FieldMap;
import org.wpilib.drivers.vision.limelight.Limelight;
import org.wpilib.drivers.vision.limelight.PipelineConfiguration;
import org.wpilib.driverstation.DriverStationErrors;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.math.interpolation.TimeInterpolatableBuffer;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N3;
import org.wpilib.math.util.MathUtil;
import org.wpilib.networktables.DoubleArrayPublisher;
import org.wpilib.networktables.DoubleArraySubscriber;
import org.wpilib.networktables.DoublePublisher;
import org.wpilib.networktables.DoubleSubscriber;
import org.wpilib.networktables.IntegerPublisher;
import org.wpilib.networktables.IntegerSubscriber;
import org.wpilib.networktables.NetworkTable;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.networktables.NetworkTablesJNI;
import org.wpilib.networktables.PubSubOption;
import org.wpilib.networktables.RawPublisher;
import org.wpilib.networktables.StringSubscriber;
import org.wpilib.telemetry.Telemetry;
import org.wpilib.telemetry.TelemetryLoggable;
import org.wpilib.telemetry.TelemetryTable;

/**
 * Simulated Limelight camera for desktop simulation. Publishes {@code results_msgpack} envelopes
 * and reads the same NetworkTables control keys as a physical camera. 3D poses use right-handed
 * NWU, pixel coordinates use top-left origin, and {@code tx}/{@code ty} use the centered Limelight
 * optical frame (+tx right, +ty up). Timing uses WPILib's simulated NetworkTables/HAL clock, so
 * {@code SimHooks.pauseTiming()} and {@code SimHooks.stepTiming()} advance frames
 * deterministically. Only AprilTag pipelines are simulated; other pipeline types report no targets.
 */
public final class LimelightSim implements AutoCloseable, TelemetryLoggable {
  /** Field coordinate origin used by {@link #update} and {@link #logTelemetry()}. */
  public enum Origin {
    /** WPI Blue alliance origin (default). */
    WPIBLUE,
    /** WPI Red alliance origin. */
    WPIRED,
    /** Field-center origin. */
    CENTERED
  }

  private static final double TAG_HALF_SIZE_FALLBACK = 0.1651 / 2;
  private static final double AMBIGUITY_GAIN = 0.35;
  private static final double FLIP_THRESHOLD = 0.2;
  private static final int FLIP_HOLD_MIN_FRAMES = 5;
  private static final int FLIP_HOLD_MAX_FRAMES = 25;
  private static final double ANGLE_NOISE_PER_PIXEL = 0.05;
  private static final double RANGE_GAIN = Math.sqrt(2);
  private static final double POSE_HISTORY_WINDOW_SECONDS = 0.5;

  static final double NT_TICKS_PER_SECOND = 1.0e9;

  private final String name;
  private String telemetryPath;
  private final LimelightHardware hardware;
  private final SimCamera cameraModel;
  private final RawPublisher resultsPublisher;
  private final IntegerPublisher protocolPublisher;
  private final DoubleArrayPublisher payloadsPublisher;
  private final IntegerPublisher codePipelineEnabledPublisher;
  private final DoublePublisher txPublisher;
  private final DoublePublisher tyPublisher;

  private final DoubleSubscriber throttleSubscriber;
  private final DoubleSubscriber pipelineSubscriber;
  private final StringSubscriber sharedMapSubscriber;
  private final DoubleArraySubscriber cameraPoseSubscriber;
  private final IntegerSubscriber codePipelineEnableSubscriber;
  private final StringSubscriber codePipelineSubscriber;
  private final IntegerSubscriber ignoreSharedOrientationSubscriber;
  private final DoubleArraySubscriber robotOrientationSubscriber;
  private final DoubleArraySubscriber sharedRobotOrientationSubscriber;
  private final DoubleArraySubscriber fiducialIdFiltersSubscriber;
  private final DoubleArraySubscriber fiducialOffsetSubscriber;
  private final DoubleSubscriber priorityIdSubscriber;
  private final DoubleArraySubscriber cropSubscriber;
  private final DoubleArraySubscriber keystoneSubscriber;
  private final DoubleSubscriber imuModeSubscriber;
  private final DoubleSubscriber imuAssistAlphaSubscriber;

  private final Map<Integer, SimPipeline> pipelines = new HashMap<>();
  // Per tag: [flipped (0/1), next frame index to redraw].
  private final Map<Integer, long[]> flipStates = new HashMap<>();

  private final Random random = new Random();
  private double historyWindowSeconds = POSE_HISTORY_WINDOW_SECONDS;
  private TimeInterpolatableBuffer<Pose3d> poseHistory =
      TimeInterpolatableBuffer.createBuffer(historyWindowSeconds);
  private TimeInterpolatableBuffer<Rotation3d> orientationHistory =
      TimeInterpolatableBuffer.createBuffer(historyWindowSeconds);
  private double lastSampleSeconds = Double.NEGATIVE_INFINITY;

  private SimFieldMap fieldMap;
  private SimFieldMap explicitFieldMap;
  private String lastSharedMapRaw = "";
  private long lastSharedMapChange = -1;
  private boolean sharedMapActive;
  private String sharedMapState = "off";

  private String lastOverrideRaw = "";
  private SimPipeline cachedOverridePipeline;
  private boolean overrideParseError;
  private boolean overrideActive;
  private String overrideState = "off";

  private Pose3d cameraPoseRobotSpace;
  private double frameRate;
  private double maxRangeMeters = 8.0;
  private double maxViewAngleDegrees = 75.0;
  private double pixelNoiseSigma = 0.25;
  private static final double MT2_NOISE_FACTOR = 0.5;
  private double captureLatencyMinMs = 4;
  private double captureLatencyMaxMs = 8;
  private double targetingLatencyMinMs = 10;
  private double targetingLatencyMaxMs = 25;
  private double disconnectsPerSecond = 0;
  private double reconnectSeconds = 2.0;
  private double disconnectedUntilSeconds = Double.NEGATIVE_INFINITY;
  private boolean connected = true;
  private Origin origin = Origin.WPIBLUE;

  private boolean warnedNoMap;
  private boolean warnedNoCameraPose;

  private long frameIndex;
  private double lastFrameSeconds = Double.NEGATIVE_INFINITY;
  private double imuBootYawDegrees = Double.NaN;
  private double imuYawOffsetDegrees;
  private int[] visibleTagIds = new int[0];

  private Pose3d vizCameraPose = Pose3d.ZERO;
  private Pose3d[] vizVisibleTags = new Pose3d[0];
  private long[] vizVisibleTagIds = new long[0];
  private Pose2d vizRobotPose = Pose2d.ZERO;
  private Pose3d vizRobotPose3d = Pose3d.ZERO;
  private Pose3d[] vizMapTags = new Pose3d[0];
  private long[] vizMapTagIds = new long[0];
  private SimFieldMap cachedVizMap;

  /**
   * Creates a simulated camera matching an existing {@link Limelight} instance.
   *
   * @param camera Limelight instance to match.
   * @param hardware Camera hardware preset.
   */
  public LimelightSim(Limelight camera, LimelightHardware hardware) {
    this(Objects.requireNonNull(camera, "camera").getName(), hardware);
  }

  /**
   * Creates a simulated camera by NetworkTables name.
   *
   * @param name Camera NetworkTables name.
   * @param hardware Camera hardware preset.
   */
  public LimelightSim(String name, LimelightHardware hardware) {
    Objects.requireNonNull(hardware, "hardware");
    if (name == null || name.isEmpty()) {
      name = "limelight";
    }
    this.name = name;
    this.telemetryPath = "limelight_sim/" + name;
    this.hardware = hardware;
    this.cameraModel = new SimCamera(hardware);
    this.frameRate = hardware.getFrameRateHz();
    NetworkTableInstance instance = NetworkTableInstance.getDefault();
    NetworkTable table = instance.getTable(name);
    resultsPublisher =
        table.getRawTopic("results_msgpack").publish("msgpack", PubSubOption.SEND_ALL);
    protocolPublisher = table.getIntegerTopic("protover").publish();
    protocolPublisher.set(Limelight.SUPPORTED_PROTOCOL_VERSION);
    payloadsPublisher = table.getDoubleArrayTopic("payloads").publish();
    codePipelineEnabledPublisher = table.getIntegerTopic("getcodepipeline_enabled").publish();
    txPublisher = table.getDoubleTopic("tx").publish();
    tyPublisher = table.getDoubleTopic("ty").publish();
    throttleSubscriber = table.getDoubleTopic("throttle_set").subscribe(0.0);
    pipelineSubscriber = table.getDoubleTopic("pipeline").subscribe(0.0);
    NetworkTable sharedTable = instance.getTable("limelightshared");
    sharedMapSubscriber = sharedTable.getStringTopic("map_set").subscribe("");
    cameraPoseSubscriber =
        table.getDoubleArrayTopic("camerapose_robotspace_set").subscribe(new double[0]);
    codePipelineEnableSubscriber = table.getIntegerTopic("codepipeline_enable_set").subscribe(0);
    codePipelineSubscriber = table.getStringTopic("codepipeline_set").subscribe("");
    ignoreSharedOrientationSubscriber =
        table.getIntegerTopic("robot_orientation_ignoreshared_set").subscribe(0);
    robotOrientationSubscriber =
        table.getDoubleArrayTopic("robot_orientation_set").subscribe(new double[0]);
    sharedRobotOrientationSubscriber =
        sharedTable.getDoubleArrayTopic("robot_orientation_set").subscribe(new double[0]);
    fiducialIdFiltersSubscriber =
        table.getDoubleArrayTopic("fiducial_id_filters_set").subscribe(new double[0]);
    fiducialOffsetSubscriber =
        table.getDoubleArrayTopic("fiducial_offset_set").subscribe(new double[0]);
    priorityIdSubscriber = table.getDoubleTopic("priorityid").subscribe(-1.0);
    cropSubscriber = table.getDoubleArrayTopic("crop").subscribe(new double[0]);
    keystoneSubscriber = table.getDoubleArrayTopic("keystone_set").subscribe(new double[0]);
    imuModeSubscriber = table.getDoubleTopic("imumode_set").subscribe(0.0);
    imuAssistAlphaSubscriber = table.getDoubleTopic("imuassistalpha_set").subscribe(0.001);
  }

  /**
   * Sets the field map directly (used when no shared map is published).
   *
   * @param map Field map.
   * @return This instance for chaining.
   */
  public LimelightSim withFieldMap(FieldMap map) {
    Objects.requireNonNull(map, "map");
    SimFieldMap parsed = SimFieldMap.parse(map.getContents());
    explicitFieldMap = parsed;
    if (!sharedMapActive) {
      fieldMap = parsed;
    }
    return this;
  }

  /**
   * Sets the camera pose in robot space (used when robot code does not publish one).
   *
   * @param pose Camera pose in robot space.
   * @return This instance for chaining.
   */
  public LimelightSim withCameraPose(Pose3d pose) {
    cameraPoseRobotSpace = Objects.requireNonNull(pose, "pose");
    return this;
  }

  /**
   * Assigns a pipeline configuration to an index (0-9).
   *
   * @param index Pipeline index (0-9).
   * @param config Pipeline configuration.
   * @return This instance for chaining.
   */
  public LimelightSim withPipeline(int index, PipelineConfiguration config) {
    validatePipelineIndex(index);
    Objects.requireNonNull(config, "config");
    pipelines.put(index, SimPipeline.parse(config.getContents()));
    return this;
  }

  /**
   * Clears any pipeline assignment at the given index (0-9).
   *
   * @param index Pipeline index (0-9).
   * @return This instance for chaining.
   */
  public LimelightSim clearPipeline(int index) {
    validatePipelineIndex(index);
    pipelines.remove(index);
    return this;
  }

  private static void validatePipelineIndex(int index) {
    if (index < 0 || index > 9) {
      throw new IllegalArgumentException("Pipeline index must be 0-9, got " + index);
    }
  }

  /**
   * Seeds the random number generator for repeatable runs.
   *
   * @param seed Random seed.
   * @return This instance for chaining.
   */
  public LimelightSim withSeed(long seed) {
    random.setSeed(seed);
    return this;
  }

  /**
   * Sets maximum AprilTag detection range in meters (default 8).
   *
   * @param meters Maximum detection range in meters.
   * @return This instance for chaining.
   */
  public LimelightSim withMaxRangeMeters(double meters) {
    maxRangeMeters = Math.max(0.1, meters);
    return this;
  }

  /**
   * Sets maximum tag viewing angle from tag normal in degrees (default 75).
   *
   * @param degrees Maximum viewing angle in degrees.
   * @return This instance for chaining.
   */
  public LimelightSim withMaxViewAngleDegrees(double degrees) {
    maxViewAngleDegrees = Math.clamp(degrees, 0.0, 90.0);
    return this;
  }

  /**
   * Sets corner detection noise standard deviation in pixels (default 0.25; 0 = exact).
   *
   * @param pixels Noise standard deviation in pixels.
   * @return This instance for chaining.
   */
  public LimelightSim withPixelNoise(double pixels) {
    pixelNoiseSigma = Math.max(0.0, pixels);
    return this;
  }

  /**
   * Sets the capture latency range in milliseconds (default 4-8 ms).
   *
   * @param minMillis Minimum capture latency in milliseconds.
   * @param maxMillis Maximum capture latency in milliseconds.
   * @return This instance for chaining.
   */
  public LimelightSim withCaptureLatencyMillis(double minMillis, double maxMillis) {
    captureLatencyMinMs = Math.max(0.0, Math.min(minMillis, maxMillis));
    captureLatencyMaxMs = Math.max(0.0, Math.max(minMillis, maxMillis));
    updateHistoryWindow();
    return this;
  }

  /**
   * Sets the targeting latency range in milliseconds (default 10-25 ms).
   *
   * @param minMillis Minimum targeting latency in milliseconds.
   * @param maxMillis Maximum targeting latency in milliseconds.
   * @return This instance for chaining.
   */
  public LimelightSim withTargetingLatencyMillis(double minMillis, double maxMillis) {
    targetingLatencyMinMs = Math.max(0.0, Math.min(minMillis, maxMillis));
    targetingLatencyMaxMs = Math.max(0.0, Math.max(minMillis, maxMillis));
    updateHistoryWindow();
    return this;
  }

  private void updateHistoryWindow() {
    double required =
        Math.max(
            POSE_HISTORY_WINDOW_SECONDS,
            (captureLatencyMaxMs + targetingLatencyMaxMs) / 1000.0 + 0.1);
    if (required > historyWindowSeconds) {
      historyWindowSeconds = required;
      poseHistory = TimeInterpolatableBuffer.createBuffer(historyWindowSeconds);
      orientationHistory = TimeInterpolatableBuffer.createBuffer(historyWindowSeconds);
    }
  }

  /**
   * Overrides the hardware preset nominal frame rate in Hz.
   *
   * @param frameRateHz Frame rate in Hz.
   * @return This instance for chaining.
   */
  public LimelightSim withFrameRateHz(double frameRateHz) {
    frameRate = Math.max(1.0, frameRateHz);
    return this;
  }

  /**
   * Simulates random camera disconnections (off by default).
   *
   * @param disconnectsPerSecond Expected disconnections per second (0 disables).
   * @param reconnectSeconds Downtime duration in seconds.
   * @return This instance for chaining.
   */
  public LimelightSim withDisconnections(double disconnectsPerSecond, double reconnectSeconds) {
    this.disconnectsPerSecond = Math.max(0.0, disconnectsPerSecond);
    this.reconnectSeconds = Math.max(0.0, reconnectSeconds);
    return this;
  }

  /**
   * Sets whether this simulated camera is connected. While disconnected, {@link #update} stops
   * publishing frames.
   *
   * @param connected True to publish frames, false to simulate a camera disconnect.
   */
  public void setConnected(boolean connected) {
    this.connected = connected;
    if (connected) {
      disconnectedUntilSeconds = Double.NEGATIVE_INFINITY;
    }
  }

  /**
   * Sets the field coordinate origin used by {@link #update} and {@link #logTelemetry()} (default
   * {@link Origin#WPIBLUE}).
   *
   * @param origin Field coordinate origin.
   * @return This instance for chaining.
   */
  public LimelightSim withOrigin(Origin origin) {
    Objects.requireNonNull(origin, "origin");
    if (this.origin != origin) {
      this.origin = origin;
      this.poseHistory.clear();
      this.orientationHistory.clear();
      this.cachedVizMap = null;
    }
    return this;
  }

  /**
   * Sets the telemetry path used by {@link #logTelemetry()} (default {@code limelight_sim/<name>}).
   *
   * @param path Telemetry path.
   * @return This instance for chaining.
   * @throws NullPointerException if {@code path} is null.
   * @throws IllegalArgumentException if {@code path} is empty.
   */
  public LimelightSim withTelemetryPath(String path) {
    Objects.requireNonNull(path, "path");
    if (path.isEmpty()) {
      throw new IllegalArgumentException("Telemetry path must not be empty");
    }
    this.telemetryPath = path;
    return this;
  }

  /** Logs this simulator to WPILib {@link Telemetry} under its configured telemetry path. */
  public void logTelemetry() {
    Telemetry.log(telemetryPath, this);
  }

  private static int clampInt(double value, int lo, int hi, int fallback) {
    return Double.isFinite(value) ? (int) Math.clamp(value, lo, hi) : fallback;
  }

  private static boolean isFinitePose(Pose3d pose) {
    var q = pose.getRotation().getQuaternion();
    return Double.isFinite(pose.getX())
        && Double.isFinite(pose.getY())
        && Double.isFinite(pose.getZ())
        && Double.isFinite(q.getW())
        && Double.isFinite(q.getX())
        && Double.isFinite(q.getY())
        && Double.isFinite(q.getZ());
  }

  private static boolean allFinite(double[] values) {
    for (double v : values) {
      if (!Double.isFinite(v)) {
        return false;
      }
    }
    return true;
  }

  /**
   * Advances the simulation with the true 2D robot pose in the configured {@link Origin} (default
   * {@link Origin#WPIBLUE}).
   *
   * @param robotPose True 2D robot pose.
   */
  public void update(Pose2d robotPose) {
    Objects.requireNonNull(robotPose, "robotPose");
    update(new Pose3d(robotPose));
  }

  /**
   * Advances the simulation with the true 3D robot pose in the configured {@link Origin} (default
   * {@link Origin#WPIBLUE}).
   *
   * @param robotPose True 3D robot pose.
   */
  public void update(Pose3d robotPose) {
    Objects.requireNonNull(robotPose, "robotPose");
    if (!isFinitePose(robotPose)) {
      return;
    }
    long nowTicks = NetworkTablesJNI.now();
    double nowSeconds = nowTicks / NT_TICKS_PER_SECOND;
    if (nowSeconds < lastFrameSeconds) {
      lastFrameSeconds = Double.NEGATIVE_INFINITY;
      disconnectedUntilSeconds = Double.NEGATIVE_INFINITY;
      imuBootYawDegrees = Double.NaN;
      imuYawOffsetDegrees = 0.0;
      poseHistory.clear();
      orientationHistory.clear();
    }
    if (nowSeconds < lastSampleSeconds) {
      poseHistory.clear();
      orientationHistory.clear();
    }
    lastSampleSeconds = nowSeconds;
    poseHistory.addSample(nowSeconds, robotPose);
    Rotation3d currentOrientation = publishedRobotOrientationRotation();
    if (currentOrientation != null) {
      orientationHistory.addSample(nowSeconds, currentOrientation);
    }
    int throttle = clampInt(throttleSubscriber.get(), 0, 1000, 0);
    double period = (throttle + 1) / Math.max(1.0, frameRate);
    if (nowSeconds - lastFrameSeconds < period - 1e-9) {
      return;
    }
    double dt = Double.isFinite(lastFrameSeconds) ? (nowSeconds - lastFrameSeconds) : period;
    lastFrameSeconds = nowSeconds;
    if (!connected || nowSeconds < disconnectedUntilSeconds) {
      return;
    }
    if (disconnectsPerSecond > 0
        && random.nextDouble() < 1.0 - Math.exp(-disconnectsPerSecond * dt)) {
      disconnectedUntilSeconds = nowSeconds + reconnectSeconds;
      return;
    }
    frameIndex++;

    refreshFieldMap();
    final Pose3d cameraRobot = currentCameraPose();
    final SimPipeline pipeline = currentPipeline();
    final int pipelineIndex = clampInt(pipelineSubscriber.get(), 0, 9, 0);

    Frame frame = new Frame();
    frame.captureLatencyMs = uniform(captureLatencyMinMs, captureLatencyMaxMs);
    frame.targetingLatencyMs = uniform(targetingLatencyMinMs, targetingLatencyMaxMs);
    double captureSeconds =
        nowSeconds - (frame.captureLatencyMs + frame.targetingLatencyMs) / 1000.0;
    Pose3d sampledPose = poseHistory.getSample(captureSeconds).orElse(robotPose);
    frame.robotPoseCenter = toCenter(sampledPose);
    frame.cameraPoseRobot = cameraRobot;
    frame.captureOrientation =
        orientationHistory
            .getSample(captureSeconds)
            .orElse(currentOrientation != null ? currentOrientation : Rotation3d.ZERO);
    frame.dtSeconds = dt;
    frame.imuMode = hardware.hasIMU() ? clampInt(imuModeSubscriber.get(), 0, 4, 0) : 0;
    double rawAlpha = imuAssistAlphaSubscriber.get();
    frame.imuAssistAlpha = Double.isFinite(rawAlpha) && rawAlpha > 0.0 ? rawAlpha : 0.001;
    double robotYawDeg = Math.toDegrees(frame.robotPoseCenter.getRotation().getZ());
    if (hardware.hasIMU()) {
      if (Double.isNaN(imuBootYawDegrees)) {
        imuBootYawDegrees = robotYawDeg;
      }
      frame.internalYawDegrees = wrapDegrees(robotYawDeg - imuBootYawDegrees);
      double externalYawDeg = Math.toDegrees(frame.captureOrientation.getZ());
      if (frame.imuMode == 1) {
        imuYawOffsetDegrees = wrapDegrees(frame.internalYawDegrees - externalYawDeg);
      } else if (frame.imuMode == 4) {
        assistImuOffset(frame.internalYawDegrees, externalYawDeg, frame.imuAssistAlpha, dt);
      }
    } else {
      frame.internalYawDegrees = 0.0;
    }
    resolveImuYaw(frame);
    frame.pipelineIndex = pipelineIndex;
    frame.pipelineType = pipeline.type;
    frame.sendCorners = pipeline.sendCorners;

    if (fieldMap != null && pipeline.isAprilTag()) {
      observe(frame, pipeline);
    }
    visibleTagIds = frame.visibleIds();

    updateVisualizationState(frame);
    byte[] envelope = encode(frame, nowSeconds);
    resultsPublisher.set(envelope, nowTicks);
    payloadsPublisher.set(new double[] {0, envelope.length});
    codePipelineEnabledPublisher.set(overrideActive ? 1 : 0);
    publishBasicTargeting(frame);
  }

  private void publishBasicTargeting(Frame frame) {
    Observation primary = primaryTarget(frame);
    txPublisher.set(primary == null ? 0.0 : primary.tx);
    tyPublisher.set(primary == null ? 0.0 : primary.ty);
  }

  /**
   * Returns the tag IDs visible in the most recent simulated frame.
   *
   * @return Copy of visible tag IDs.
   */
  public int[] getVisibleTagIds() {
    return visibleTagIds.clone();
  }

  @Override
  public void close() {
    resultsPublisher.close();
    protocolPublisher.close();
    payloadsPublisher.close();
    codePipelineEnabledPublisher.close();
    txPublisher.close();
    tyPublisher.close();
    throttleSubscriber.close();
    pipelineSubscriber.close();
    sharedMapSubscriber.close();
    cameraPoseSubscriber.close();
    codePipelineEnableSubscriber.close();
    codePipelineSubscriber.close();
    ignoreSharedOrientationSubscriber.close();
    robotOrientationSubscriber.close();
    sharedRobotOrientationSubscriber.close();
    fiducialIdFiltersSubscriber.close();
    fiducialOffsetSubscriber.close();
    priorityIdSubscriber.close();
    cropSubscriber.close();
    keystoneSubscriber.close();
    imuModeSubscriber.close();
    imuAssistAlphaSubscriber.close();
  }

  private void refreshFieldMap() {
    long change = sharedMapSubscriber.getLastChange();
    if (change == lastSharedMapChange
        && (fieldMap != null || warnedNoMap || "parseError".equals(sharedMapState))) {
      return;
    }
    lastSharedMapChange = change;
    String shared = sharedMapSubscriber.get();
    if (!shared.isEmpty()) {
      if (!shared.equals(lastSharedMapRaw)) {
        lastSharedMapRaw = shared;
        SimFieldMap parsed = parseFieldMap(shared, "shared map");
        if (parsed != null) {
          fieldMap = parsed;
          sharedMapActive = true;
          sharedMapState = "active";
        } else {
          fieldMap = explicitFieldMap;
          sharedMapActive = false;
          sharedMapState = "parseError";
        }
      }
      return;
    }
    if (!lastSharedMapRaw.isEmpty()) {
      lastSharedMapRaw = "";
      sharedMapActive = false;
      sharedMapState = "off";
      fieldMap = explicitFieldMap;
    }
    if (fieldMap == null && !warnedNoMap) {
      warnedNoMap = true;
      DriverStationErrors.reportWarning(
          "LimelightSim - "
              + name
              + ": no field map. Publish one with Limelight.setSharedMap or call withFieldMap. "
              + "The sim will see no tags until then.",
          false);
    }
  }

  private SimFieldMap parseFieldMap(String contents, String source) {
    try {
      return SimFieldMap.parse(contents);
    } catch (IllegalArgumentException ex) {
      DriverStationErrors.reportWarning(
          "LimelightSim - " + name + ": could not parse the " + source + ": " + ex.getMessage(),
          false);
      return null;
    }
  }

  private Pose3d currentCameraPose() {
    double[] published = cameraPoseSubscriber.get();
    if (published.length >= 6 && allFinite(published) && !isZero(published)) {
      return new Pose3d(
          new Translation3d(published[0], published[1], published[2]),
          new Rotation3d(
              Math.toRadians(published[3]),
              Math.toRadians(published[4]),
              Math.toRadians(published[5])));
    }
    if (cameraPoseRobotSpace != null) {
      return cameraPoseRobotSpace;
    }
    if (!warnedNoCameraPose) {
      warnedNoCameraPose = true;
      DriverStationErrors.reportWarning(
          "LimelightSim - "
              + name
              + ": no camera pose. Pass one to the Limelight constructor or call withCameraPose. "
              + "Using the robot center.",
          false);
    }
    return Pose3d.ZERO;
  }

  private SimPipeline currentPipeline() {
    boolean enabled = codePipelineEnableSubscriber.get() != 0;
    if (enabled) {
      String override = codePipelineSubscriber.get();
      if (override.isEmpty()) {
        overrideActive = false;
        overrideState = "noString";
      } else {
        if (!override.equals(lastOverrideRaw)) {
          lastOverrideRaw = override;
          cachedOverridePipeline = SimPipeline.tryParse(override);
          overrideParseError = cachedOverridePipeline == null;
        }
        if (overrideParseError) {
          overrideActive = false;
          overrideState = "parseError";
        } else {
          overrideActive = true;
          overrideState = "active";
          return cachedOverridePipeline;
        }
      }
    } else {
      overrideActive = false;
      overrideState = "off";
    }
    int index = clampInt(pipelineSubscriber.get(), 0, 9, 0);
    return pipelines.getOrDefault(index, SimPipeline.defaultAprilTag());
  }

  private double[] publishedRobotOrientation() {
    boolean ignoreShared = ignoreSharedOrientationSubscriber.get() != 0;
    double[] own = robotOrientationSubscriber.get();
    if (ignoreShared) {
      return own;
    }
    double[] shared = sharedRobotOrientationSubscriber.get();
    return shared.length > 0 ? shared : own;
  }

  private Rotation3d publishedRobotOrientationRotation() {
    double[] orient = publishedRobotOrientation();
    if (orient.length == 0 || !Double.isFinite(orient[0])) {
      return null;
    }
    double yaw = orient[0];
    double pitch = orient.length > 2 && Double.isFinite(orient[2]) ? orient[2] : 0.0;
    double roll = orient.length > 4 && Double.isFinite(orient[4]) ? orient[4] : 0.0;
    return new Rotation3d(Math.toRadians(roll), Math.toRadians(pitch), Math.toRadians(yaw));
  }

  private static double wrapDegrees(double degrees) {
    return MathUtil.inputModulus(degrees, -180.0, 180.0);
  }

  private void assistImuOffset(
      double internalYawDeg, double targetYawDeg, double baseAlpha, double dtSeconds) {
    double targetOffset = wrapDegrees(internalYawDeg - targetYawDeg);
    double gain = Math.clamp(baseAlpha * (dtSeconds * 90.0), 0.0001, 0.1);
    imuYawOffsetDegrees =
        wrapDegrees(imuYawOffsetDegrees + gain * wrapDegrees(targetOffset - imuYawOffsetDegrees));
  }

  private void resolveImuYaw(Frame frame) {
    frame.imuYawOffsetDegrees = hardware.hasIMU() ? imuYawOffsetDegrees : 0.0;
    frame.fusedImuYawDegrees =
        hardware.hasIMU() ? wrapDegrees(frame.internalYawDegrees - imuYawOffsetDegrees) : 0.0;
    frame.mt2Rotation =
        (hardware.hasIMU() && frame.imuMode >= 2)
            ? new Rotation3d(
                frame.captureOrientation.getX(),
                frame.captureOrientation.getY(),
                Math.toRadians(frame.fusedImuYawDegrees))
            : frame.captureOrientation;
  }

  private static final class Frame {
    Pose3d robotPoseCenter;
    Pose3d cameraPoseRobot;
    Rotation3d captureOrientation = Rotation3d.ZERO;
    Rotation3d mt2Rotation = Rotation3d.ZERO;
    double dtSeconds;
    int imuMode;
    double imuAssistAlpha = 0.001;
    double internalYawDegrees;
    double imuYawOffsetDegrees;
    double fusedImuYawDegrees;
    int pipelineIndex;
    String pipelineType;
    boolean sendCorners;

    double captureLatencyMs;
    double targetingLatencyMs;
    boolean priorityMissing;
    final List<Observation> observations = new ArrayList<>();
    Pose3d mt1PoseCenter;
    Pose3d mt2PoseCenter;
    double[] mt1StdDevs = new double[6];
    double[] mt2StdDevs = new double[6];
    double avgDistance;
    double avgArea;
    double span;

    int[] visibleIds() {
      int[] ids = new int[observations.size()];
      for (int i = 0; i < ids.length; i++) {
        ids[i] = observations.get(i).tag.id();
      }
      return ids;
    }
  }

  private static final class Observation {
    SimFieldMap.Tag tag;
    Pose3d tagCamera;
    Pose3d tagRobot;
    Pose3d robotFieldMt1;
    Pose3d robotFieldMt2;
    double[][] corners;
    double tx;
    double ty;
    double txp;
    double typ;
    double txnc;
    double tync;
    double area;
    double distance;
    double ambiguity;
    double sizePixels;
    Translation3d poiTag = Translation3d.ZERO;
    double poiDistance;
    boolean flipped;
    Pose3d tagCameraEstimate;
    Pose3d cameraTagEstimate;
    Pose3d tagRobotEstimate;
    Pose3d robotTagEstimate;
  }

  private void observe(Frame frame, SimPipeline pipeline) {
    Pose3d robotCenter = frame.robotPoseCenter;
    final Transform3d robotToCamera =
        new Transform3d(
            frame.cameraPoseRobot.getTranslation(), frame.cameraPoseRobot.getRotation());
    Pose3d cameraCenter = robotCenter.transformBy(robotToCamera);
    double[] idFilterOverride = fiducialIdFiltersSubscriber.get();
    double[] poiOverride = fiducialOffsetSubscriber.get();
    double[][] cropQuad = cropQuad(pipeline);

    for (SimFieldMap.Tag tag : fieldMap.tags) {
      boolean allowed =
          idFilterOverride.length > 0
              ? allowedByOverride(idFilterOverride, tag.id())
              : pipeline.allowsId(tag.id());
      if (!allowed) {
        continue;
      }
      Pose3d tagCamera = tag.poseFieldCenter().relativeTo(cameraCenter);
      double distance = tagCamera.getTranslation().getNorm();
      if (tagCamera.getX() <= 0.05 || distance > maxRangeMeters) {
        continue;
      }
      double cosine = cameraCenter.relativeTo(tag.poseFieldCenter()).getX() / distance;
      double viewAngle = Math.toDegrees(Math.acos(Math.clamp(cosine, -1.0, 1.0)));
      if (cosine <= 0 || viewAngle > maxViewAngleDegrees) {
        continue;
      }
      double half =
          tag.sizeMeters() > 0
              ? tag.sizeMeters() / 2
              : (pipeline.tagSizeMeters > 0 ? pipeline.tagSizeMeters / 2 : TAG_HALF_SIZE_FALLBACK);
      double[][] cornerOffsets = {{half, -half}, {-half, -half}, {-half, half}, {half, half}};
      double[][] corners = new double[4][];
      boolean visible = true;
      for (int i = 0; i < 4 && visible; i++) {
        Translation3d cornerCamera =
            tagCamera
                .getTranslation()
                .plus(
                    new Translation3d(0, cornerOffsets[i][0], cornerOffsets[i][1])
                        .rotateBy(tagCamera.getRotation()));
        double[] pixel = cameraModel.project(cornerCamera);
        visible = pixel.length == 2 && cameraModel.inside(pixel) && insideQuad(pixel, cropQuad);
        corners[i] = pixel;
      }
      if (!visible) {
        continue;
      }
      Observation o = new Observation();
      o.tag = tag;
      o.tagCamera = tagCamera;
      o.tagRobot = tag.poseFieldCenter().relativeTo(robotCenter);
      o.corners = corners;
      o.distance = distance;
      o.poiTag = pointOfInterest(pipeline, tag, poiOverride);
      Translation3d poiCamera =
          tagCamera.getTranslation().plus(o.poiTag.rotateBy(tagCamera.getRotation()));
      o.poiDistance = poiCamera.getNorm();
      double[] poiPixel = cameraModel.project(poiCamera);
      o.txp = poiPixel.length == 2 ? poiPixel[0] : 0.0;
      o.typ = poiPixel.length == 2 ? poiPixel[1] : 0.0;
      o.txnc = cameraModel.txDegrees(poiCamera) + gaussian(ANGLE_NOISE_PER_PIXEL * pixelNoiseSigma);
      o.tync = cameraModel.tyDegrees(poiCamera) + gaussian(ANGLE_NOISE_PER_PIXEL * pixelNoiseSigma);
      o.area = cameraModel.areaPercent(corners);
      double[] crossDegrees = crosshairOffsetDegrees(pipeline, o.area / 100.0);
      o.tx = o.txnc - crossDegrees[0];
      o.ty = o.tync - crossDegrees[1];
      o.sizePixels = meanSidePixels(corners);
      frame.observations.add(o);
    }
    if (frame.observations.isEmpty()) {
      return;
    }
    sortTargets(frame, pipeline.sortMode);
    estimatePoses(frame, robotCenter, robotToCamera);
  }

  private void sortTargets(Frame frame, int sortMode) {
    List<Observation> targets = frame.observations;
    Comparator<Observation> order =
        switch (sortMode) {
          case 1 -> Comparator.comparingDouble((Observation o) -> o.area);
          case 2 -> Comparator.comparingDouble((Observation o) -> -o.ty);
          case 3 -> Comparator.comparingDouble((Observation o) -> o.ty);
          case 4 -> Comparator.comparingDouble((Observation o) -> -o.tx);
          case 5 -> Comparator.comparingDouble((Observation o) -> o.tx);
          case 6 -> Comparator.comparingDouble((Observation o) -> Math.hypot(o.tx, o.ty));
          default -> Comparator.comparingDouble((Observation o) -> -o.area);
        };
    targets.sort(order);
    int priorityId = clampInt(priorityIdSubscriber.get(), -1, Integer.MAX_VALUE, -1);
    if (priorityId >= 0) {
      boolean found = false;
      for (int i = 0; i < targets.size(); i++) {
        if (targets.get(i).tag.id() == priorityId) {
          Observation priority = targets.remove(i);
          targets.add(0, priority);
          found = true;
          break;
        }
      }
      frame.priorityMissing = !found;
    }
  }

  private double[][] cropQuad(SimPipeline pipeline) {
    double xMin = Math.clamp(Math.min(pipeline.cropXMin, pipeline.cropXMax), -1.0, 1.0);
    double xMax = Math.clamp(Math.max(pipeline.cropXMin, pipeline.cropXMax), -1.0, 1.0);
    double yMin = Math.clamp(Math.min(pipeline.cropYMin, pipeline.cropYMax), -1.0, 1.0);
    double yMax = Math.clamp(Math.max(pipeline.cropYMin, pipeline.cropYMax), -1.0, 1.0);
    double[] crop = cropSubscriber.get();
    boolean clearedCrop =
        crop.length >= 4 && crop[0] == -1 && crop[1] == 1 && crop[2] == -1 && crop[3] == 1;
    if (crop.length >= 4 && allFinite(crop) && !isZero(crop) && !clearedCrop) {
      xMin = Math.clamp(Math.min(crop[0], crop[1]), -1.0, 1.0);
      xMax = Math.clamp(Math.max(crop[0], crop[1]), -1.0, 1.0);
      yMin = Math.clamp(Math.min(crop[2], crop[3]), -1.0, 1.0);
      yMax = Math.clamp(Math.max(crop[2], crop[3]), -1.0, 1.0);
    }
    double perspectiveH = pipeline.perspectiveH;
    double perspectiveV = pipeline.perspectiveV;
    if (perspectiveH == 0 && perspectiveV == 0) {
      double[] keystone = keystoneSubscriber.get();
      if (keystone.length == 2 && allFinite(keystone) && !isZero(keystone)) {
        perspectiveH = keystone[0];
        perspectiveV = keystone[1];
      }
    }
    perspectiveH = Math.clamp(perspectiveH, -0.95, 0.95);
    perspectiveV = Math.clamp(perspectiveV, -0.95, 0.95);

    double left = (xMin + 1) / 2 * cameraModel.width;
    double right = (xMax + 1) / 2 * cameraModel.width;
    double top = (1 - (yMax + 1) / 2) * cameraModel.height;
    double bottom = (1 - (yMin + 1) / 2) * cameraModel.height;
    double w = right - left;
    double h = bottom - top;
    double[][] quad = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
    if (perspectiveH > 0.001) {
      quad[1][1] += perspectiveH * h * 0.5;
      quad[2][1] -= perspectiveH * h * 0.5;
    } else if (perspectiveH < -0.001) {
      quad[0][1] += -perspectiveH * h * 0.5;
      quad[3][1] -= -perspectiveH * h * 0.5;
    }
    if (perspectiveV > 0.001) {
      quad[3][0] += perspectiveV * w * 0.5;
      quad[2][0] -= perspectiveV * w * 0.5;
    } else if (perspectiveV < -0.001) {
      quad[0][0] += -perspectiveV * w * 0.5;
      quad[1][0] -= -perspectiveV * w * 0.5;
    }
    return quad;
  }

  private static boolean insideQuad(double[] p, double[][] quad) {
    for (int i = 0; i < 4; i++) {
      double[] a = quad[i];
      double[] b = quad[(i + 1) % 4];
      double cross = (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
      if (cross < 0) {
        return false;
      }
    }
    return true;
  }

  private double[] crosshairOffsetDegrees(SimPipeline pipeline, double normalizedArea) {
    double[] cross = pipeline.crosshair(normalizedArea);
    if (cross[0] == 0 && cross[1] == 0) {
      return new double[2];
    }
    double[] crossPixel = cameraModel.normalizedToPixel(cross[0], cross[1]);
    double[] centerPixel = cameraModel.normalizedToPixel(0, 0);
    double[] atCross = cameraModel.pixelToDegrees(crossPixel[0], crossPixel[1]);
    double[] atCenter = cameraModel.pixelToDegrees(centerPixel[0], centerPixel[1]);
    return new double[] {atCross[0] - atCenter[0], atCross[1] - atCenter[1]};
  }

  // Precedence: pipeline POI -> robot override -> field map POI (if enabled).
  private static Translation3d pointOfInterest(
      SimPipeline pipeline, SimFieldMap.Tag tag, double[] override) {
    if (!isZero(pipeline.poi)) {
      return new Translation3d(pipeline.poi[0], pipeline.poi[1], pipeline.poi[2]);
    }
    if (override.length == 3 && allFinite(override) && !isZero(override)) {
      return new Translation3d(override[0], override[1], override[2]);
    }
    if (pipeline.useMapPoi && tag.poi().length == 3) {
      return new Translation3d(tag.poi()[0], tag.poi()[1], tag.poi()[2]);
    }
    return Translation3d.ZERO;
  }

  private static boolean isZero(double[] values) {
    for (double v : values) {
      if (v != 0) {
        return false;
      }
    }
    return true;
  }

  private void estimatePoses(Frame frame, Pose3d robotCenter, Transform3d robotToCamera) {
    int count = frame.observations.size();
    double sumDistance = 0;
    double sumArea = 0;
    for (Observation o : frame.observations) {
      sumDistance += o.distance;
      sumArea += o.area;
    }
    frame.avgDistance = sumDistance / count;
    frame.avgArea = sumArea / count;
    frame.span = 0;
    for (Observation a : frame.observations) {
      for (Observation b : frame.observations) {
        frame.span =
            Math.max(
                frame.span,
                a.tag
                    .poseFieldCenter()
                    .getTranslation()
                    .getDistance(b.tag.poseFieldCenter().getTranslation()));
      }
    }
    double focal = cameraModel.focalLengthPixels();
    double sumXy = 0;
    double sumYaw = 0;
    for (Observation o : frame.observations) {
      double angular = pixelNoiseSigma / focal;
      double lateral = o.distance * angular;
      double range = RANGE_GAIN * o.distance * pixelNoiseSigma / Math.max(1.0, o.sizePixels);
      double yaw = 2.0 * pixelNoiseSigma / Math.max(1.0, o.sizePixels);
      sumXy += Math.hypot(lateral, range) / Math.sqrt(2);
      sumYaw += yaw;
      o.ambiguity = ambiguityOf(o);
      o.flipped = flipState(o);
      Pose3d base = o.flipped ? mirroredTagCamera(o) : o.tagCamera;
      double roll = pixelNoiseSigma / Math.max(1.0, o.sizePixels);
      o.tagCameraEstimate =
          new Pose3d(
              base.getTranslation()
                  .plus(new Translation3d(gaussian(range), gaussian(lateral), gaussian(lateral))),
              base.getRotation()
                  .rotateBy(new Rotation3d(gaussian(roll), gaussian(yaw), gaussian(yaw))));
      o.cameraTagEstimate = Pose3d.ZERO.relativeTo(o.tagCameraEstimate);
      o.tagRobotEstimate =
          new Pose3d(robotToCamera.getTranslation(), robotToCamera.getRotation())
              .transformBy(
                  new Transform3d(
                      o.tagCameraEstimate.getTranslation(), o.tagCameraEstimate.getRotation()));
      o.robotTagEstimate = Pose3d.ZERO.relativeTo(o.tagRobotEstimate);
      o.robotFieldMt1 =
          o.tag
              .poseFieldCenter()
              .transformBy(
                  new Transform3d(
                          o.tagRobotEstimate.getTranslation(), o.tagRobotEstimate.getRotation())
                      .inverse());
    }
    double rootCount = Math.sqrt(count);
    double mt1Xy = sumXy / count / rootCount;
    double mt1Yaw = Math.toDegrees(sumYaw / count / rootCount);
    double mt2Xy = mt1Xy * MT2_NOISE_FACTOR;
    frame.mt1StdDevs = new double[] {mt1Xy, mt1Xy, mt1Xy / 2, mt1Yaw / 2, mt1Yaw / 2, mt1Yaw};
    frame.mt2StdDevs = new double[] {mt2Xy, mt2Xy, mt2Xy / 2, 0.1, 0.1, 0.1};

    Pose3d mt1Center =
        count == 1 ? frame.observations.get(0).robotFieldMt1 : noisy(robotCenter, mt1Xy, mt1Yaw);
    if (hardware.hasIMU()
        && frame.imuMode == 3
        && (count > 1 || frame.observations.get(0).ambiguity < 0.5)) {
      assistImuOffset(
          frame.internalYawDegrees,
          Math.toDegrees(mt1Center.getRotation().getZ()),
          frame.imuAssistAlpha,
          frame.dtSeconds);
      resolveImuYaw(frame);
    }
    Rotation3d publishedRotation = frame.mt2Rotation;
    Translation3d mt2Sum = Translation3d.ZERO;
    for (Observation o : frame.observations) {
      Translation3d tagFromRobot = o.tagRobot.getTranslation().rotateBy(publishedRotation);
      Translation3d tagRobotPos = o.tag.poseFieldCenter().getTranslation().minus(tagFromRobot);
      o.robotFieldMt2 =
          new Pose3d(
              new Translation3d(
                  tagRobotPos.getX(), tagRobotPos.getY(), robotCenter.getTranslation().getZ()),
              publishedRotation);
      mt2Sum = mt2Sum.plus(tagRobotPos);
    }
    Translation3d mt2Position =
        new Translation3d(
            mt2Sum.getX() / count, mt2Sum.getY() / count, robotCenter.getTranslation().getZ());
    Pose3d mt2Center =
        new Pose3d(
            noisy(new Pose3d(mt2Position, publishedRotation), mt2Xy, 0).getTranslation(),
            publishedRotation);
    frame.mt1PoseCenter = mt1Center;
    frame.mt2PoseCenter = mt2Center;
  }

  private boolean flipState(Observation o) {
    long[] state = flipStates.get(o.tag.id());
    if (state == null || frameIndex >= state[1]) {
      boolean flipped = random.nextDouble() < flipProbability(o.ambiguity);
      long hold =
          FLIP_HOLD_MIN_FRAMES + random.nextInt(FLIP_HOLD_MAX_FRAMES - FLIP_HOLD_MIN_FRAMES + 1);
      state = new long[] {flipped ? 1 : 0, frameIndex + hold};
      flipStates.put(o.tag.id(), state);
    }
    return state[0] == 1;
  }

  private double ambiguityOf(Observation o) {
    if (pixelNoiseSigma <= 0) {
      return 0;
    }
    double cue = edgeAsymmetryPixels(o.corners);
    return Math.min(1.0, AMBIGUITY_GAIN * pixelNoiseSigma / Math.max(cue, 1e-6));
  }

  private static double edgeAsymmetryPixels(double[][] c) {
    double top = Math.hypot(c[3][0] - c[2][0], c[3][1] - c[2][1]);
    double bottom = Math.hypot(c[0][0] - c[1][0], c[0][1] - c[1][1]);
    double left = Math.hypot(c[0][0] - c[3][0], c[0][1] - c[3][1]);
    double right = Math.hypot(c[1][0] - c[2][0], c[1][1] - c[2][1]);
    return Math.abs(top - bottom) + Math.abs(left - right);
  }

  private static double flipProbability(double ambiguity) {
    if (ambiguity <= FLIP_THRESHOLD) {
      return 0;
    }
    return 0.5 * (ambiguity - FLIP_THRESHOLD) / (1.0 - FLIP_THRESHOLD);
  }

  private static double meanSidePixels(double[][] corners) {
    double sum = 0;
    for (int i = 0; i < corners.length; i++) {
      double[] a = corners[i];
      double[] b = corners[(i + 1) % corners.length];
      sum += Math.hypot(a[0] - b[0], a[1] - b[1]);
    }
    return sum / corners.length;
  }

  private Pose3d noisy(Pose3d pose, double xySigma, double yawSigmaDegrees) {
    return new Pose3d(
        pose.getTranslation()
            .plus(new Translation3d(gaussian(xySigma), gaussian(xySigma), gaussian(xySigma / 2))),
        pose.getRotation()
            .rotateBy(new Rotation3d(0, 0, Math.toRadians(gaussian(yawSigmaDegrees)))));
  }

  // Reflects the tag's tilt across the viewing ray from tag to camera.
  private static Pose3d mirroredTagCamera(Observation o) {
    Translation3d t = o.tagCamera.getTranslation();
    Vector<N3> toCamera = t.toVector().times(-1.0);
    Vector<N3> tagNormal =
        new Translation3d(1, 0, 0).rotateBy(o.tagCamera.getRotation()).toVector();
    Rotation3d unlean = new Rotation3d(tagNormal, toCamera);
    return new Pose3d(t, o.tagCamera.getRotation().rotateBy(unlean).rotateBy(unlean));
  }

  private Pose3d blueToCenter(Pose3d blue) {
    if (fieldMap == null) {
      return blue;
    }
    return new Pose3d(
        blue.getTranslation()
            .minus(
                new Translation3d(
                    fieldMap.fieldLengthMeters / 2, fieldMap.fieldWidthMeters / 2, 0)),
        blue.getRotation());
  }

  private Pose3d centerToBlue(Pose3d center) {
    if (fieldMap == null) {
      return center;
    }
    return new Pose3d(
        center
            .getTranslation()
            .plus(
                new Translation3d(
                    fieldMap.fieldLengthMeters / 2, fieldMap.fieldWidthMeters / 2, 0)),
        center.getRotation());
  }

  private Pose3d toCenter(Pose3d pose) {
    return switch (origin) {
      case WPIBLUE -> blueToCenter(pose);
      case WPIRED -> centerToRed(pose);
      case CENTERED -> pose;
    };
  }

  private Pose3d fromCenter(Pose3d center) {
    return switch (origin) {
      case WPIBLUE -> centerToBlue(center);
      case WPIRED -> centerToRed(center);
      case CENTERED -> center;
    };
  }

  private Pose3d centerToRed(Pose3d center) {
    if (fieldMap == null) {
      return center;
    }
    return new Pose3d(
        new Translation3d(
            fieldMap.fieldLengthMeters / 2 - center.getX(),
            fieldMap.fieldWidthMeters / 2 - center.getY(),
            center.getZ()),
        center.getRotation().rotateBy(new Rotation3d(0, 0, Math.PI)));
  }

  private static boolean allowedByOverride(double[] filter, int id) {
    if (filter.length == 0) {
      return true;
    }
    for (double v : filter) {
      if (Double.isFinite(v) && (int) v == id) {
        return true;
      }
    }
    return false;
  }

  private double uniform(double min, double max) {
    return min + random.nextDouble() * (max - min);
  }

  private double gaussian(double sigma) {
    return sigma <= 0 ? 0 : random.nextGaussian() * sigma;
  }

  private byte[] encode(Frame frame, double nowSeconds) {
    boolean valid = !frame.observations.isEmpty();
    Observation primary = primaryTarget(frame);
    MsgPackWriter w = new MsgPackWriter();
    w.mapHeader(40);
    w.entry("v", valid);
    w.entry("ts", nowSeconds * 1000.0);
    w.entry("ts_us", (long) (nowSeconds * 1e6));
    w.entry("ts_sys", System.currentTimeMillis() * 1000L);
    w.entry("fidx", frameIndex);
    w.entry("tl", frame.targetingLatencyMs);
    w.entry("cl", frame.captureLatencyMs);
    w.entry("pID", (long) frame.pipelineIndex);
    w.entry("pTYPE", frame.pipelineType);
    w.entry("stdev_mt1", valid ? frame.mt1StdDevs : new double[6]);
    w.entry("stdev_mt2", valid ? frame.mt2StdDevs : new double[6]);
    w.entry("botpose", poseArray(valid ? frame.mt1PoseCenter : null));
    w.entry("botpose_wpiblue", poseArray(valid ? centerToBlue(frame.mt1PoseCenter) : null));
    w.entry("botpose_wpired", poseArray(valid ? centerToRed(frame.mt1PoseCenter) : null));
    w.entry("botpose_orb", poseArray(valid ? frame.mt2PoseCenter : null));
    w.entry("botpose_orb_wpiblue", poseArray(valid ? centerToBlue(frame.mt2PoseCenter) : null));
    w.entry("botpose_orb_wpired", poseArray(valid ? centerToRed(frame.mt2PoseCenter) : null));
    w.entry("botpose_tagcount", (long) frame.observations.size());
    w.entry("botpose_span", frame.span);
    w.entry("botpose_avgdist", frame.avgDistance);
    w.entry("botpose_avgarea", frame.avgArea);
    w.entry("t6c_rs", poseArray(frame.cameraPoseRobot));
    w.entry("tx", primary == null ? 0.0 : primary.tx);
    w.entry("ty", primary == null ? 0.0 : primary.ty);
    w.entry("txnc", primary == null ? 0.0 : primary.txnc);
    w.entry("tync", primary == null ? 0.0 : primary.tync);
    w.entry("ta", primary == null ? 0.0 : primary.area);
    w.entry("tdist", primary == null ? 0.0 : primary.poiDistance);
    w.string("Fiducial");
    w.arrayHeader(frame.observations.size());
    for (Observation o : frame.observations) {
      w.mapHeader(18);
      w.entry("fID", (long) o.tag.id());
      w.entry("fam", o.tag.family());
      w.entry("fielded", true);
      w.entry("ambig", o.ambiguity);
      w.entry("tx", o.tx);
      w.entry("ty", o.ty);
      w.entry("txp", o.txp);
      w.entry("typ", o.typ);
      w.entry("tx_nocross", o.txnc);
      w.entry("ty_nocross", o.tync);
      w.entry("ta", o.area);
      w.string("pts");
      if (frame.sendCorners) {
        w.arrayHeader(4);
        for (double[] corner : o.corners) {
          w.doubles(
              new double[] {
                corner[0] + gaussian(pixelNoiseSigma), corner[1] + gaussian(pixelNoiseSigma)
              });
        }
      } else {
        w.arrayHeader(0);
      }
      w.entry("t6c_ts", poseArray(o.cameraTagEstimate));
      w.entry("t6t_cs", poseArray(o.tagCameraEstimate));
      w.entry("t6t_rs", poseArray(o.tagRobotEstimate));
      w.entry("t6r_ts", poseArray(o.robotTagEstimate));
      w.entry("t6r_fs", poseArray(o.robotFieldMt1));
      w.entry("t6r_fs_orb", poseArray(o.robotFieldMt2));
    }
    w.string("imu");
    writeImu(w, frame);
    w.string("botorient");
    w.mapHeader(3);
    w.entry("imumode", (long) frame.imuMode);
    w.entry("alpha", frame.imuAssistAlpha);
    w.entry("interpbotyaw", Math.toDegrees(frame.mt2Rotation.getZ()));
    w.string("hw");
    w.mapHeader(7);
    w.entry("temp", 45.0);
    w.entry("cpu", 30.0);
    w.entry("ram", 40.0);
    w.entry("fps", frameRate);
    w.entry("dfree", 1000L);
    w.entry("dtot", 4000L);
    w.entry("cid", "sim");
    w.string("intrinsics");
    w.mapHeader(7);
    w.entry("customcal", false);
    w.entry("hfov", cameraModel.hfovDegrees());
    w.entry("vfov", cameraModel.vfovDegrees());
    w.entry("resw", (double) hardware.getWidthPixels());
    w.entry("resh", (double) hardware.getHeightPixels());
    w.entry("cameramatrix", hardware.getCameraMatrix());
    w.entry("distcoeffs", hardware.getDistortion());
    w.entry("hwtype", (long) hardware.getHardwareType());
    w.entry("codepipeline", overrideActive ? 1L : 0L);
    w.entry("codepipelinestate", overrideState);
    w.entry("codemap", sharedMapActive ? 1L : 0L);
    w.entry("codemapstate", sharedMapState);
    w.entry("ntconnected", true);
    w.entry("ignorent", false);
    return w.toByteArray();
  }

  private void writeImu(MsgPackWriter w, Frame frame) {
    Rotation3d imuRot =
        hardware.hasIMU()
            ? frame.cameraPoseRobot.getRotation().rotateBy(frame.robotPoseCenter.getRotation())
            : Rotation3d.ZERO;
    var q =
        new Rotation3d(imuRot.getX(), imuRot.getY(), Math.toRadians(frame.internalYawDegrees))
            .getQuaternion();
    Translation3d accel = new Translation3d(0, 0, 9.81).rotateBy(imuRot.inverse());
    w.mapHeader(3);
    w.entry("quat", new double[] {q.getW(), q.getX(), q.getY(), q.getZ()});
    w.entry("yaw_offset", frame.imuYawOffsetDegrees);
    w.entry(
        "data",
        new double[] {
          frame.fusedImuYawDegrees,
          Math.toDegrees(imuRot.getX()),
          Math.toDegrees(imuRot.getY()),
          frame.internalYawDegrees,
          0,
          0,
          0,
          accel.getX(),
          accel.getY(),
          accel.getZ()
        });
  }

  private static Observation primaryTarget(Frame frame) {
    return (frame.observations.isEmpty() || frame.priorityMissing)
        ? null
        : frame.observations.get(0);
  }

  private static double[] poseArray(Pose3d pose) {
    if (pose == null) {
      return new double[6];
    }
    return new double[] {
      pose.getX(),
      pose.getY(),
      pose.getZ(),
      Math.toDegrees(pose.getRotation().getX()),
      Math.toDegrees(pose.getRotation().getY()),
      Math.toDegrees(pose.getRotation().getZ())
    };
  }

  @Override
  public void logTo(TelemetryTable table) {
    table.log("cameraPose_fieldspace", vizCameraPose, Pose3d.struct);
    table.log("visibleTags", vizVisibleTags, Pose3d.struct);
    table.log("visibleTagIds", vizVisibleTagIds);
    table.log("robotPose", vizRobotPose, Pose2d.struct);
    table.log("robotPose3d", vizRobotPose3d, Pose3d.struct);
    table.log("mapTags", vizMapTags, Pose3d.struct);
    table.log("mapTagIds", vizMapTagIds);
  }

  private void updateVisualizationState(Frame frame) {
    refreshMapVisualization();
    Pose3d robotViz = fromCenter(frame.robotPoseCenter);
    vizCameraPose =
        robotViz.transformBy(
            new Transform3d(
                frame.cameraPoseRobot.getTranslation(), frame.cameraPoseRobot.getRotation()));
    Pose3d[] tags = new Pose3d[frame.observations.size()];
    long[] ids = new long[frame.observations.size()];
    for (int i = 0; i < tags.length; i++) {
      tags[i] = fromCenter(frame.observations.get(i).tag.poseFieldCenter());
      ids[i] = frame.observations.get(i).tag.id();
    }
    vizVisibleTags = tags;
    vizVisibleTagIds = ids;
    vizRobotPose = robotViz.toPose2d();
    vizRobotPose3d = robotViz;
  }

  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  private void refreshMapVisualization() {
    if (fieldMap == cachedVizMap) {
      return;
    }
    cachedVizMap = fieldMap;
    if (fieldMap == null) {
      vizMapTags = new Pose3d[0];
      vizMapTagIds = new long[0];
      return;
    }
    Pose3d[] poses = new Pose3d[fieldMap.tags.size()];
    long[] ids = new long[poses.length];
    for (int i = 0; i < poses.length; i++) {
      poses[i] = fromCenter(fieldMap.tags.get(i).poseFieldCenter());
      ids[i] = fieldMap.tags.get(i).id();
    }
    vizMapTags = poses;
    vizMapTagIds = ids;
  }
}
