// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import org.wpilib.math.geometry.Pose3d;
import org.wpilib.networktables.NetworkTablesJNI;

/** The complete decoded results for one frame. All fields come from one MessagePack payload. */
public class LimelightResults {
  /** True if at least one target is valid in this frame. */
  public boolean valid;

  /** Legacy timestamp in milliseconds since vision-process boot. */
  public double timestampMillis;

  /** Microseconds since vision-process boot. */
  public long timestampMicros;

  /** System wall-clock time in microseconds since epoch. */
  public long systemTimestampMicros;

  /** NetworkTables server time in microseconds. 0 if the camera is not connected to a server. */
  public long ntTimestampMicros;

  /** Frame counter starting at 0, or -1 before the first frame. */
  public long frameIndex = -1;

  /** Targeting/pipeline latency in milliseconds. */
  public double targetingLatencyMillis;

  /** Capture latency in milliseconds. */
  public double captureLatencyMillis;

  /** Active pipeline index. */
  public int pipelineIndex = -1;

  /** Active pipeline type (e.g. "pipe_fiducial"). */
  public String pipelineType = "";

  /** Focus metric for focus-assist. */
  public double focusMetric;

  /**
   * Camera-reported MegaTag1 standard deviations [x, y, z, roll, pitch, yaw]. Telemetry only; do
   * not use for fusion.
   */
  public double[] stdDevsMT1 = new double[6];

  /**
   * Camera-reported MegaTag2 standard deviations [x, y, z, roll, pitch, yaw]. Telemetry only; do
   * not use for fusion.
   */
  public double[] stdDevsMT2 = new double[6];

  /** MegaTag1 robot pose in field space (field-center origin). */
  public Pose3d robotPoseMT1 = Pose3d.ZERO;

  /** MegaTag1 robot pose in field space (red alliance origin). */
  public Pose3d robotPoseMT1WpiRed = Pose3d.ZERO;

  /** MegaTag1 robot pose in field space (blue alliance origin). */
  public Pose3d robotPoseMT1WpiBlue = Pose3d.ZERO;

  /** MegaTag2 robot pose in field space (field-center origin). */
  public Pose3d robotPoseMT2 = Pose3d.ZERO;

  /** MegaTag2 robot pose in field space (red alliance origin). */
  public Pose3d robotPoseMT2WpiRed = Pose3d.ZERO;

  /** MegaTag2 robot pose in field space (blue alliance origin). */
  public Pose3d robotPoseMT2WpiBlue = Pose3d.ZERO;

  /** Number of AprilTags contributing to the botpose estimates. */
  public int reportedTagCount;

  /** Max distance between contributing tags in meters. */
  public double tagSpanMeters;

  /** Average distance to contributing tags in meters. */
  public double avgTagDistanceMeters;

  /** Average area of contributing tags (percentage of image). */
  public double avgTagAreaPercent;

  /** Camera pose in robot space. */
  public Pose3d cameraPoseRobotSpace = Pose3d.ZERO;

  /** Data set by a python snapscript via llpython. */
  public double[] pythonOutput = new double[0];

  /** Horizontal offset from crosshair to primary target in degrees. */
  public double txDegrees;

  /** Vertical offset from crosshair to primary target in degrees. */
  public double tyDegrees;

  /** Horizontal offset from principal pixel to primary target in degrees. */
  public double txDegreesNoCrosshair;

  /** Vertical offset from principal pixel to primary target in degrees. */
  public double tyDegreesNoCrosshair;

  /** Primary target area (percentage of image, 0-100). */
  public double targetAreaPercent;

  /** 3D distance from camera to primary target in meters. */
  public double targetDistanceMeters;

  /** Retroreflective/color targets. */
  public RetroTarget[] retroTargets = new RetroTarget[0];

  /** Fiducial/AprilTag targets. */
  public FiducialTarget[] fiducialTargets = new FiducialTarget[0];

  /** Neural detector targets. */
  public DetectorTarget[] detectorTargets = new DetectorTarget[0];

  /** Accepted neural classifier targets. */
  public ClassifierTarget[] classifierTargets = new ClassifierTarget[0];

  /** Classifier results below the confidence threshold. For visualization and debugging. */
  public ClassifierTarget[] classifierTargetsRejected = new ClassifierTarget[0];

  /** Barcode/QR targets. */
  public BarcodeTarget[] barcodeTargets = new BarcodeTarget[0];

  /** Object counter targets. */
  public CounterTarget[] counterTargets = new CounterTarget[0];

  /** OCR targets. */
  public OCRTarget[] ocrTargets = new OCRTarget[0];

  /** Internal IMU state. */
  public IMUData imu = new IMUData();

  /** Camera hardware stats. */
  public HardwareData hardware = new HardwareData();

  /** Rewind buffer state. */
  public RewindData rewind = new RewindData();

  /** Robot orientation state used for MegaTag2. */
  public RobotOrientationData robotOrientation = new RobotOrientationData();

  /** Active camera intrinsics. */
  public CameraIntrinsics intrinsics = new CameraIntrinsics();

  /** Image source index. */
  public int imageSource;

  /** Hardware type identifier. */
  public int hardwareType;

  /** UI refresh counter. */
  public int uiRefresh;

  /** True if the camera is ignoring NetworkTables input. */
  public boolean ignoreNT;

  /** True if the camera is connected to a NetworkTables server. */
  public boolean ntConnected;

  /** True if the camera is running a robot-published pipeline configuration override. */
  public boolean pipelineConfigurationOverrideActive;

  /** Pipeline configuration override state reported by the camera. */
  public PipelineConfigurationOverrideState pipelineConfigurationOverrideState =
      PipelineConfigurationOverrideState.OFF;

  /** True if the camera is localizing against the robot-published shared field map. */
  public boolean sharedMapActive;

  /** Shared field map state reported by the camera. */
  public SharedMapState sharedMapState = SharedMapState.OFF;

  /** Time spent decoding this envelope in robot code, in milliseconds. */
  public double parseLatencyMillis;

  /** Local NetworkTables time when this frame arrived, in seconds (0 if not from the network). */
  public double receiveTimestampSeconds;

  /** Non-empty if the envelope failed to decode. */
  public String error = "";

  /** Frame health status as observed when read or decoded. */
  public Status status = Status.NO_DATA;

  boolean fromLiveSubscriber;

  /** Creates an empty default results envelope. */
  public LimelightResults() {}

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
   * Returns true if this frame is fresh, decoded cleanly, and has a valid target.
   *
   * @return True if a valid target is present
   */
  public boolean hasTarget() {
    return status == Status.OK && valid;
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
   * Returns the full 3D robot pose for the given estimate type.
   *
   * @param type Estimate algorithm and origin
   * @return Full 3D robot pose
   */
  public Pose3d getRobotPose(PoseEstimateType type) {
    if (type == null) {
      return Pose3d.ZERO;
    }
    return switch (type) {
      case MT1_WPIBLUE -> robotPoseMT1WpiBlue;
      case MT1_WPIRED -> robotPoseMT1WpiRed;
      case MT1_CENTERED -> robotPoseMT1;
      case MT2_WPIBLUE -> robotPoseMT2WpiBlue;
      case MT2_WPIRED -> robotPoseMT2WpiRed;
      case MT2_CENTERED -> robotPoseMT2;
    };
  }
}
