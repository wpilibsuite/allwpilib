// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose3d;
import org.wpilib.networktables.NetworkTablesJNI;

/** The complete decoded results for one frame. All fields come from one MessagePack payload. */
public class LimelightResults {
  /** True if at least one target is valid in this frame. */
  public final boolean valid;

  /** Legacy timestamp in milliseconds since vision-process boot. */
  public final double timestampMillis;

  /** Microseconds since vision-process boot. */
  public final long timestampMicros;

  /** System wall-clock time in microseconds since epoch. */
  public final long systemTimestampMicros;

  /** NetworkTables server time in microseconds. 0 if the camera is not connected to a server. */
  public final long ntTimestampMicros;

  /** Frame counter starting at 0, or -1 before the first frame. */
  public final long frameIndex;

  /** Targeting/pipeline latency in milliseconds. */
  public final double targetingLatencyMillis;

  /** Capture latency in milliseconds. */
  public final double captureLatencyMillis;

  /** Active pipeline index. */
  public final double pipelineIndex;

  /** Active pipeline type (e.g. "pipe_fiducial"). */
  public final String pipelineType;

  /** Focus metric for focus-assist. */
  public final double focusMetric;

  /**
   * Camera-reported MegaTag1 standard deviations [x, y, z, roll, pitch, yaw]. Telemetry only; do
   * not use for fusion.
   */
  public final double[] stdDevsMT1;

  /**
   * Camera-reported MegaTag2 standard deviations [x, y, z, roll, pitch, yaw]. Telemetry only; do
   * not use for fusion.
   */
  public final double[] stdDevsMT2;

  final double[] robotPoseMT1;
  final double[] robotPoseMT1WpiRed;
  final double[] robotPoseMT1WpiBlue;
  final double[] robotPoseMT2;
  final double[] robotPoseMT2WpiRed;
  final double[] robotPoseMT2WpiBlue;

  /** Number of AprilTags contributing to the botpose estimates. */
  public final int reportedTagCount;

  /** Max distance between contributing tags in meters. */
  public final double tagSpanMeters;

  /** Average distance to contributing tags in meters. */
  public final double avgTagDistanceMeters;

  /** Average area of contributing tags (percentage of image). */
  public final double avgTagAreaPercent;

  final double[] cameraPoseRobotSpace;

  /** Data set by a python snapscript via llpython. */
  public final double[] pythonOutput;

  /** Horizontal offset from crosshair to primary target in degrees. */
  public final double txDegrees;

  /** Vertical offset from crosshair to primary target in degrees. */
  public final double tyDegrees;

  /** Horizontal offset from principal pixel to primary target in degrees. */
  public final double txDegreesNoCrosshair;

  /** Vertical offset from principal pixel to primary target in degrees. */
  public final double tyDegreesNoCrosshair;

  /** Primary target area (percentage of image, 0-100). */
  public final double targetAreaPercent;

  /** 3D distance from camera to primary target in meters. */
  public final double targetDistanceMeters;

  /** Retroreflective/color targets. */
  public final RetroTarget[] retroTargets;

  /** Fiducial/AprilTag targets. */
  public final FiducialTarget[] fiducialTargets;

  /** Neural detector targets. */
  public final DetectorTarget[] detectorTargets;

  /** Accepted neural classifier targets. */
  public final ClassifierTarget[] classifierTargets;

  /** Classifier results below the confidence threshold. For visualization and debugging. */
  public final ClassifierTarget[] classifierTargetsRejected;

  /** Barcode/QR targets. */
  public final BarcodeTarget[] barcodeTargets;

  /** Object counter targets. */
  public final CounterTarget[] counterTargets;

  /** OCR targets. */
  public final OCRTarget[] ocrTargets;

  /** Internal IMU state. */
  public final IMUData imu;

  /** Camera hardware stats. */
  public final HardwareData hardware;

  /** Rewind buffer state. */
  public final RewindData rewind;

  /** Robot orientation state used for MegaTag2. */
  public final RobotOrientationData robotOrientation;

  /** Active camera intrinsics. */
  public final CameraIntrinsics intrinsics;

  /** Image source index. */
  public final int imageSource;

  /** Hardware type identifier. */
  public final int hardwareType;

  /** UI refresh counter. */
  public final int uiRefresh;

  /** True if the camera is ignoring NetworkTables input. */
  public final boolean ignoreNT;

  /** True if the camera is connected to a NetworkTables server. */
  public final boolean ntConnected;

  /** True if the camera is running a robot-published pipeline configuration override. */
  public final boolean pipelineConfigurationOverrideActive;

  /** Pipeline configuration override state reported by the camera. */
  public final PipelineConfigurationOverrideState pipelineConfigurationOverrideState;

  /** True if the camera is localizing against the robot-published shared field map. */
  public final boolean sharedMapActive;

  /** Shared field map state reported by the camera. */
  public final SharedMapState sharedMapState;

  /** Time spent decoding this envelope in robot code, in milliseconds. */
  public final double parseLatencyMillis;

  /** Local NetworkTables time when this frame arrived, in seconds (0 if not from the network). */
  public final double receiveTimestampSeconds;

  /** Non-empty if the envelope failed to decode. */
  public final String error;

  final boolean fromLiveSubscriber;

  /** Creates an empty default results envelope. */
  public LimelightResults() {
    this(new Builder());
  }

  LimelightResults(Builder b) {
    this.valid = b.valid;
    this.timestampMillis = b.timestampMillis;
    this.timestampMicros = b.timestampMicros;
    this.systemTimestampMicros = b.systemTimestampMicros;
    this.ntTimestampMicros = b.ntTimestampMicros;
    this.frameIndex = b.frameIndex;
    this.targetingLatencyMillis = b.targetingLatencyMillis;
    this.captureLatencyMillis = b.captureLatencyMillis;
    this.pipelineIndex = b.pipelineIndex;
    this.pipelineType = b.pipelineType;
    this.focusMetric = b.focusMetric;
    this.stdDevsMT1 = b.stdDevsMT1;
    this.stdDevsMT2 = b.stdDevsMT2;
    this.robotPoseMT1 = b.robotPoseMT1;
    this.robotPoseMT1WpiRed = b.robotPoseMT1WpiRed;
    this.robotPoseMT1WpiBlue = b.robotPoseMT1WpiBlue;
    this.robotPoseMT2 = b.robotPoseMT2;
    this.robotPoseMT2WpiRed = b.robotPoseMT2WpiRed;
    this.robotPoseMT2WpiBlue = b.robotPoseMT2WpiBlue;
    this.reportedTagCount = b.reportedTagCount;
    this.tagSpanMeters = b.tagSpanMeters;
    this.avgTagDistanceMeters = b.avgTagDistanceMeters;
    this.avgTagAreaPercent = b.avgTagAreaPercent;
    this.cameraPoseRobotSpace = b.cameraPoseRobotSpace;
    this.pythonOutput = b.pythonOutput;
    this.txDegrees = b.txDegrees;
    this.tyDegrees = b.tyDegrees;
    this.txDegreesNoCrosshair = b.txDegreesNoCrosshair;
    this.tyDegreesNoCrosshair = b.tyDegreesNoCrosshair;
    this.targetAreaPercent = b.targetAreaPercent;
    this.targetDistanceMeters = b.targetDistanceMeters;
    this.retroTargets = b.retroTargets;
    this.fiducialTargets = b.fiducialTargets;
    this.detectorTargets = b.detectorTargets;
    this.classifierTargets = b.classifierTargets;
    this.classifierTargetsRejected = b.classifierTargetsRejected;
    this.barcodeTargets = b.barcodeTargets;
    this.counterTargets = b.counterTargets;
    this.ocrTargets = b.ocrTargets;
    this.imu = b.imu;
    this.hardware = b.hardware;
    this.rewind = b.rewind;
    this.robotOrientation = b.robotOrientation;
    this.intrinsics = b.intrinsics;
    this.imageSource = b.imageSource;
    this.hardwareType = b.hardwareType;
    this.uiRefresh = b.uiRefresh;
    this.ignoreNT = b.ignoreNT;
    this.ntConnected = b.ntConnected;
    this.pipelineConfigurationOverrideActive = b.pipelineConfigurationOverrideActive;
    this.pipelineConfigurationOverrideState = b.pipelineConfigurationOverrideState;
    this.sharedMapActive = b.sharedMapActive;
    this.sharedMapState = b.sharedMapState;
    this.parseLatencyMillis = b.parseLatencyMillis;
    this.receiveTimestampSeconds = b.receiveTimestampSeconds;
    this.error = b.error;
    this.fromLiveSubscriber = b.fromLiveSubscriber;
  }

  static final class Builder {
    boolean valid;
    double timestampMillis;
    long timestampMicros;
    long systemTimestampMicros;
    long ntTimestampMicros;
    long frameIndex = -1;
    double targetingLatencyMillis;
    double captureLatencyMillis;
    double pipelineIndex = -1;
    String pipelineType = "";
    double focusMetric;
    double[] stdDevsMT1 = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] stdDevsMT2 = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] robotPoseMT1 = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] robotPoseMT1WpiRed = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] robotPoseMT1WpiBlue = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] robotPoseMT2 = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] robotPoseMT2WpiRed = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] robotPoseMT2WpiBlue = new double[Limelight.POSE_ARRAY_LENGTH];
    int reportedTagCount;
    double tagSpanMeters;
    double avgTagDistanceMeters;
    double avgTagAreaPercent;
    double[] cameraPoseRobotSpace = new double[Limelight.POSE_ARRAY_LENGTH];
    double[] pythonOutput = Limelight.EMPTY;
    double txDegrees;
    double tyDegrees;
    double txDegreesNoCrosshair;
    double tyDegreesNoCrosshair;
    double targetAreaPercent;
    double targetDistanceMeters;
    RetroTarget[] retroTargets = new RetroTarget[0];
    FiducialTarget[] fiducialTargets = new FiducialTarget[0];
    DetectorTarget[] detectorTargets = new DetectorTarget[0];
    ClassifierTarget[] classifierTargets = new ClassifierTarget[0];
    ClassifierTarget[] classifierTargetsRejected = new ClassifierTarget[0];
    BarcodeTarget[] barcodeTargets = new BarcodeTarget[0];
    CounterTarget[] counterTargets = new CounterTarget[0];
    OCRTarget[] ocrTargets = new OCRTarget[0];
    IMUData imu = new IMUData();
    HardwareData hardware = new HardwareData();
    RewindData rewind = new RewindData();
    RobotOrientationData robotOrientation = new RobotOrientationData();
    CameraIntrinsics intrinsics = new CameraIntrinsics();
    int imageSource;
    int hardwareType;
    int uiRefresh;
    boolean ignoreNT;
    boolean ntConnected;
    boolean pipelineConfigurationOverrideActive;
    PipelineConfigurationOverrideState pipelineConfigurationOverrideState =
        PipelineConfigurationOverrideState.OFF;
    boolean sharedMapActive;
    SharedMapState sharedMapState = SharedMapState.OFF;
    double parseLatencyMillis;
    double receiveTimestampSeconds;
    String error = "";
    boolean fromLiveSubscriber;

    LimelightResults build() {
      return new LimelightResults(this);
    }
  }

  /**
   * Returns seconds since this frame arrived, or positive infinity if no frame has been received.
   *
   * @return Seconds since this frame arrived
   */
  public double getAgeSeconds() {
    if (receiveTimestampSeconds == 0) {
      return Double.POSITIVE_INFINITY;
    }
    return NetworkTablesJNI.now() / Limelight.NT_TICKS_PER_SECOND - receiveTimestampSeconds;
  }

  /**
   * Returns the ID of the primary AprilTag, or -1 if none.
   *
   * @return Primary AprilTag ID, or -1
   */
  public int getPrimaryTagId() {
    boolean cleared =
        txDegreesNoCrosshair == 0 && tyDegreesNoCrosshair == 0 && targetAreaPercent == 0;
    return valid && fiducialTargets.length > 0 && !cleared ? fiducialTargets[0].fiducialId : -1;
  }

  /**
   * Returns total number of retro, fiducial, detector, classifier, and barcode targets.
   *
   * @return Total number of targets (excluding counter and OCR)
   */
  public int getTargetCount() {
    return retroTargets.length
        + fiducialTargets.length
        + detectorTargets.length
        + classifierTargets.length
        + barcodeTargets.length;
  }

  /**
   * Returns MegaTag1 robot pose in field space (field-center origin).
   *
   * @return MegaTag1 robot pose in field space
   */
  public Pose3d getRobotPoseMT1() {
    return Limelight.toPose3d(robotPoseMT1);
  }

  /**
   * Returns MegaTag2 robot pose in field space (field-center origin).
   *
   * @return MegaTag2 robot pose in field space
   */
  public Pose3d getRobotPoseMT2() {
    return Limelight.toPose3d(robotPoseMT2);
  }

  /**
   * Returns the full 3D robot pose for the given estimate type.
   *
   * @param type Estimate algorithm and origin
   * @return Full 3D robot pose
   */
  public Pose3d getRobotPose(PoseEstimateType type) {
    if (type == null) {
      return new Pose3d();
    }
    return Limelight.toPose3d(Limelight.poseArray(this, type));
  }

  /**
   * Returns camera pose in robot space.
   *
   * @return Camera pose in robot space
   */
  public Pose3d getCameraPoseRobotSpace() {
    return Limelight.toPose3d(cameraPoseRobotSpace);
  }
}
