// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight.sim;

import java.util.Arrays;
import java.util.Objects;

/**
 * Camera hardware presets and custom camera definitions for the simulation. Each preset carries an
 * idealized calibration derived from the camera firmware's default calibration for that model: the
 * model's focal length and radial distortion at the processing resolution, with a centered
 * principal point and zero tangential distortion, plus a nominal frame rate. The simulation
 * projects tags with this calibration and reports it in the results envelope.
 */
public final class LimelightHardware {
  /** Limelight 3. */
  public static final LimelightHardware LIMELIGHT_3 =
      new LimelightHardware(
          "Limelight 3",
          4,
          1280,
          960,
          90,
          false,
          new double[] {1038.04, 0, 639.5, 0, 1038.04, 479.5, 0, 0, 1},
          new double[] {0.186092, -0.623505, 0, 0, 0.618679});

  /** Limelight 3A. */
  public static final LimelightHardware LIMELIGHT_3A =
      new LimelightHardware(
          "Limelight 3A",
          7,
          1280,
          960,
          50,
          false,
          new double[] {1222.42, 0, 639.5, 0, 1222.42, 479.5, 0, 0, 1},
          new double[] {0.177168, -0.457341, 0, 0, 0.178259});

  /** Limelight 3G. */
  public static final LimelightHardware LIMELIGHT_3G =
      new LimelightHardware(
          "Limelight 3G",
          8,
          1280,
          800,
          120,
          false,
          new double[] {733.73, 0, 639.5, 0, 733.73, 399.5, 0, 0, 1},
          new double[] {0.133086, -0.211367, 0, 0, 0.0562197});

  /** Limelight 4. */
  public static final LimelightHardware LIMELIGHT_4 =
      new LimelightHardware(
          "Limelight 4",
          6,
          1280,
          800,
          120,
          true,
          new double[] {733.73, 0, 639.5, 0, 733.73, 399.5, 0, 0, 1},
          new double[] {0.133086, -0.211367, 0, 0, 0.0562197});

  /** Limelight 2+. */
  public static final LimelightHardware LIMELIGHT_2_PLUS =
      new LimelightHardware(
          "Limelight 2+",
          2,
          1280,
          960,
          90,
          false,
          new double[] {1038.04, 0, 639.5, 0, 1038.04, 479.5, 0, 0, 1},
          new double[] {0.186092, -0.623505, 0, 0, 0.618679});

  /** Arducam OV9281 USB on a Systemcore USB port. */
  public static final LimelightHardware ARDUCAM_OV9281_USB =
      new LimelightHardware(
          "Arducam OV9281 USB",
          11,
          1280,
          800,
          100,
          false,
          new double[] {911.63, 0, 639.5, 0, 911.63, 399.5, 0, 0, 1},
          new double[] {0.0572282, -0.0807053, 0, 0, 0.00562735});

  /** Arducam OV9782 / goBILDA Global on a Systemcore USB port. */
  public static final LimelightHardware ARDUCAM_OV9782_GOBILDA_GLOBAL =
      new LimelightHardware(
          "Arducam OV9782 / goBILDA Global",
          11,
          1280,
          800,
          30,
          false,
          new double[] {909.96, 0, 639.5, 0, 909.96, 399.5, 0, 0, 1},
          new double[] {0.0429258, -0.0716939, 0, 0, 0.0351366});

  /** Arducam OV2311 USB on a Systemcore USB port. */
  public static final LimelightHardware ARDUCAM_OV2311_USB =
      new LimelightHardware(
          "Arducam OV2311 USB",
          11,
          1600,
          1200,
          30,
          false,
          new double[] {909.56, 0, 799.5, 0, 909.56, 599.5, 0, 0, 1},
          new double[] {0.0524869, -0.0838425, 0, 0, 0.0261757});

  /** Innomaker OV9281 USB on a Systemcore USB port. */
  public static final LimelightHardware INNOMAKER_OV9281_USB =
      new LimelightHardware(
          "Innomaker OV9281 USB",
          11,
          1280,
          800,
          30,
          false,
          new double[] {911.63, 0, 639.5, 0, 911.63, 399.5, 0, 0, 1},
          new double[] {0.0572282, -0.0807053, 0, 0, 0.00562735});

  /** Logitech C930 on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_C930 =
      new LimelightHardware(
          "Logitech C930",
          11,
          1280,
          720,
          30,
          false,
          new double[] {764.91, 0, 639.5, 0, 764.91, 359.5, 0, 0, 1},
          new double[] {0.102846, -0.246179, 0, 0, 0.115151});

  /** Logitech C270 (720P, Model B) on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_C270_720P_MODEL_B =
      new LimelightHardware(
          "Logitech C270 (720P, Model B)",
          11,
          1280,
          720,
          30,
          false,
          new double[] {1017.97, 0, 639.5, 0, 1017.97, 359.5, 0, 0, 1},
          new double[] {0.150353, -0.395398, 0, 0, 0.295397});

  /** Logitech C270 (960p, Model A) on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_C270_960P_MODEL_A =
      new LimelightHardware(
          "Logitech C270 (960p, Model A)",
          11,
          1280,
          960,
          30,
          false,
          new double[] {1414.91, 0, 639.5, 0, 1414.91, 479.5, 0, 0, 1},
          new double[] {-0.00772438, 1.01085, 0, 0, -3.44199});

  /** Logi C270 HD (720p, Model C) on a Systemcore USB port. */
  public static final LimelightHardware LOGI_C270_HD_720P_MODEL_C =
      new LimelightHardware(
          "Logi C270 HD (720p, Model C)",
          11,
          1280,
          720,
          30,
          false,
          new double[] {1017.97, 0, 639.5, 0, 1017.97, 359.5, 0, 0, 1},
          new double[] {0.150353, -0.395398, 0, 0, 0.295397});

  /** Logitech C310 on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_C310 =
      new LimelightHardware(
          "Logitech C310",
          11,
          1280,
          960,
          30,
          false,
          new double[] {1428.71, 0, 639.5, 0, 1428.71, 479.5, 0, 0, 1},
          new double[] {0.0128236, 0.973018, 0, 0, -3.77275});

  /** Logitech C920 on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_C920 =
      new LimelightHardware(
          "Logitech C920",
          11,
          1280,
          720,
          30,
          false,
          new double[] {943.79, 0, 639.5, 0, 943.79, 359.5, 0, 0, 1},
          new double[] {0.0461102, -0.205109, 0, 0, 0.180565});

  /** Logitech Brio 101 on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_BRIO_101 =
      new LimelightHardware(
          "Logitech Brio 101",
          11,
          1920,
          1080,
          30,
          false,
          new double[] {1976.24, 0, 959.5, 0, 1976.24, 539.5, 0, 0, 1},
          new double[] {0.134246, -0.435181, 0, 0, 0.0251572});

  /** Logitech Brio 100 on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_BRIO_100 =
      new LimelightHardware(
          "Logitech Brio 100",
          11,
          1920,
          1080,
          30,
          false,
          new double[] {1976.24, 0, 959.5, 0, 1976.24, 539.5, 0, 0, 1},
          new double[] {0.134246, -0.435181, 0, 0, 0.0251572});

  /** NexiGo N60 FHD on a Systemcore USB port. */
  public static final LimelightHardware NEXIGO_N60_FHD =
      new LimelightHardware(
          "NexiGo N60 FHD",
          11,
          1280,
          720,
          30,
          false,
          new double[] {984.63, 0, 639.5, 0, 984.63, 359.5, 0, 0, 1},
          new double[] {-0.368234, 0.140131, 0, 0, -0.0292});

  /** Logitech C922 Pro Stream on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_C922_PRO_STREAM =
      new LimelightHardware(
          "Logitech C922 Pro Stream",
          11,
          640,
          480,
          30,
          false,
          new double[] {631.57, 0, 319.5, 0, 631.57, 239.5, 0, 0, 1},
          new double[] {0.0462719, -0.278088, 0, 0, 0.442558});

  /** Logitech 1080P Pro Stream on a Systemcore USB port. */
  public static final LimelightHardware LOGITECH_1080P_PRO_STREAM =
      new LimelightHardware(
          "Logitech 1080P Pro Stream",
          11,
          1280,
          720,
          30,
          false,
          new double[] {952.65, 0, 639.5, 0, 952.65, 359.5, 0, 0, 1},
          new double[] {0.0483612, -0.216756, 0, 0, 0.214917});

  /** Waveshare OV9281 USB on a Systemcore USB port. */
  public static final LimelightHardware WAVESHARE_OV9281_USB =
      new LimelightHardware(
          "Waveshare OV9281 USB",
          11,
          1280,
          720,
          60,
          false,
          new double[] {553.43, 0, 639.5, 0, 553.43, 359.5, 0, 0, 1},
          new double[] {-0.0828276, 0.106575, 0, 0, -0.0520991});

  /** UC60 / goBILDA Rolling on a Systemcore USB port. */
  public static final LimelightHardware UC60_GOBILDA_ROLLING =
      new LimelightHardware(
          "UC60 / goBILDA Rolling",
          11,
          1280,
          720,
          30,
          false,
          new double[] {959.79, 0, 639.5, 0, 959.79, 359.5, 0, 0, 1},
          new double[] {0.108022, -0.27471, 0, 0, 0.180799});

  /** ThriftyBot ThriftyCam on a Systemcore USB port. */
  public static final LimelightHardware THRIFTYBOT_THRIFTYCAM =
      new LimelightHardware(
          "ThriftyBot ThriftyCam",
          11,
          1600,
          1304,
          60,
          false,
          new double[] {1377.29, 0, 799.5, 0, 1377.29, 651.5, 0, 0, 1},
          new double[] {-0.0170546, -0.0354667, 0, 0, 0.0650215});

  /** ThriftyBot ThriftiestCam on a Systemcore USB port. */
  public static final LimelightHardware THRIFTYBOT_THRIFTIESTCAM =
      new LimelightHardware(
          "ThriftyBot ThriftiestCam",
          11,
          1280,
          800,
          120,
          false,
          new double[] {738.16, 0, 639.5, 0, 738.16, 399.5, 0, 0, 1},
          new double[] {0.123602, -0.200682, 0, 0, 0.0551351});

  /** Microsoft LifeCam HD-3000 on a Systemcore USB port. */
  public static final LimelightHardware MICROSOFT_LIFECAM_HD_3000 =
      new LimelightHardware(
          "Microsoft LifeCam HD-3000",
          11,
          1280,
          720,
          30,
          false,
          new double[] {1117.93, 0, 639.5, 0, 1117.93, 359.5, 0, 0, 1},
          new double[] {0.159433, -1.21423, 0, 0, 2.27954});

  /** Sony PS3 Eye on a Systemcore USB port. */
  public static final LimelightHardware SONY_PS3_EYE =
      new LimelightHardware(
          "Sony PS3 Eye",
          11,
          640,
          480,
          30,
          false,
          new double[] {543.34, 0, 319.5, 0, 543.34, 239.5, 0, 0, 1},
          new double[] {-0.112718, 0.183095, 0, 0, -0.0740009});

  private final String label;
  private final int hardwareType;
  private final int widthPixels;
  private final int heightPixels;
  private final double frameRate;
  private final boolean imu;
  private final double[] cameraMatrix;
  private final double[] distortion;

  /**
   * Creates a custom distortion-free pinhole camera from resolution, horizontal field of view, and
   * frame rate.
   *
   * @param widthPixels Processing resolution width in pixels (must be positive).
   * @param heightPixels Processing resolution height in pixels (must be positive).
   * @param horizontalFovDegrees Horizontal field of view in degrees (must be in (0, 180)).
   * @param frameRateHz Nominal frame rate in Hz (must be positive).
   * @throws IllegalArgumentException if any dimension, field of view, or frame rate is out of
   *     range.
   */
  public LimelightHardware(
      int widthPixels, int heightPixels, double horizontalFovDegrees, double frameRateHz) {
    this(
        "Custom",
        0,
        widthPixels,
        heightPixels,
        frameRateHz,
        false,
        pinholeMatrix(widthPixels, heightPixels, horizontalFovDegrees),
        new double[5]);
  }

  /**
   * Creates a custom calibrated camera with an explicit 3x3 OpenCV camera matrix and 5-element
   * distortion vector.
   *
   * @param widthPixels Processing resolution width in pixels (must be positive).
   * @param heightPixels Processing resolution height in pixels (must be positive).
   * @param frameRateHz Nominal frame rate in Hz (must be positive).
   * @param cameraMatrix 3x3 row-major camera matrix (length 9).
   * @param distortion OpenCV distortion coefficients {@code [k1, k2, p1, p2, k3]} (length 5).
   * @throws NullPointerException if {@code cameraMatrix} or {@code distortion} is null.
   * @throws IllegalArgumentException if dimensions/frame rate are non-positive or array lengths do
   *     not match.
   */
  public LimelightHardware(
      int widthPixels,
      int heightPixels,
      double frameRateHz,
      double[] cameraMatrix,
      double[] distortion) {
    this(widthPixels, heightPixels, frameRateHz, cameraMatrix, distortion, false, 0);
  }

  /**
   * Creates a custom calibrated camera with an explicit 3x3 OpenCV camera matrix, 5-element
   * distortion vector, IMU capability, and hardware type identifier.
   *
   * @param widthPixels Processing resolution width in pixels (must be positive).
   * @param heightPixels Processing resolution height in pixels (must be positive).
   * @param frameRateHz Nominal frame rate in Hz (must be positive).
   * @param cameraMatrix 3x3 row-major camera matrix (length 9).
   * @param distortion OpenCV distortion coefficients {@code [k1, k2, p1, p2, k3]} (length 5).
   * @param hasIMU True if the camera has a built-in IMU.
   * @param hardwareType Hardware type number reported in the results envelope.
   * @throws NullPointerException if {@code cameraMatrix} or {@code distortion} is null.
   * @throws IllegalArgumentException if dimensions/frame rate are non-positive or array lengths do
   *     not match.
   */
  public LimelightHardware(
      int widthPixels,
      int heightPixels,
      double frameRateHz,
      double[] cameraMatrix,
      double[] distortion,
      boolean hasIMU,
      int hardwareType) {
    this(
        "Custom",
        hardwareType,
        widthPixels,
        heightPixels,
        frameRateHz,
        hasIMU,
        copyAndValidate(cameraMatrix, 9, "cameraMatrix"),
        copyAndValidate(distortion, 5, "distortion"));
  }

  private LimelightHardware(
      String label,
      int hardwareType,
      int widthPixels,
      int heightPixels,
      double frameRate,
      boolean imu,
      double[] cameraMatrix,
      double[] distortion) {
    if (widthPixels <= 0 || heightPixels <= 0) {
      throw new IllegalArgumentException("Camera resolution must be positive");
    }
    if (frameRate <= 0.0) {
      throw new IllegalArgumentException("Camera frame rate must be positive");
    }
    this.label = label;
    this.hardwareType = hardwareType;
    this.widthPixels = widthPixels;
    this.heightPixels = heightPixels;
    this.frameRate = frameRate;
    this.imu = imu;
    this.cameraMatrix = cameraMatrix;
    this.distortion = distortion;
  }

  private static double[] pinholeMatrix(
      int widthPixels, int heightPixels, double horizontalFovDegrees) {
    if (widthPixels <= 0 || heightPixels <= 0) {
      throw new IllegalArgumentException("Camera resolution must be positive");
    }
    if (horizontalFovDegrees <= 0.0 || horizontalFovDegrees >= 180.0) {
      throw new IllegalArgumentException("Horizontal FOV must be between 0 and 180 degrees");
    }
    double focal = (0.5 * widthPixels) / Math.tan(Math.toRadians(horizontalFovDegrees) / 2.0);
    double cx = 0.5 * widthPixels - 0.5;
    double cy = 0.5 * heightPixels - 0.5;
    return new double[] {focal, 0, cx, 0, focal, cy, 0, 0, 1};
  }

  private static double[] copyAndValidate(double[] values, int expectedLength, String name) {
    Objects.requireNonNull(values, name);
    if (values.length != expectedLength) {
      throw new IllegalArgumentException(
          name + " must have length " + expectedLength + ", got " + values.length);
    }
    return Arrays.copyOf(values, values.length);
  }

  /**
   * Returns the human-readable camera name.
   *
   * @return Human-readable camera name.
   */
  public String getLabel() {
    return label;
  }

  /**
   * Returns the hardware type number the camera reports in the results envelope.
   *
   * @return Hardware type identifier.
   */
  public int getHardwareType() {
    return hardwareType;
  }

  /**
   * Returns the processing resolution width in pixels.
   *
   * @return Width in pixels.
   */
  public int getWidthPixels() {
    return widthPixels;
  }

  /**
   * Returns the processing resolution height in pixels.
   *
   * @return Height in pixels.
   */
  public int getHeightPixels() {
    return heightPixels;
  }

  /**
   * Returns the nominal frame rate in frames per second (Hz).
   *
   * @return Nominal frame rate in Hz.
   */
  public double getFrameRateHz() {
    return frameRate;
  }

  /**
   * Returns true if this camera has a built-in IMU.
   *
   * @return True if camera has a built-in IMU.
   */
  public boolean hasIMU() {
    return imu;
  }

  /**
   * Returns a copy of the 3x3 row-major camera matrix at the processing resolution.
   *
   * @return Copy of 3x3 row-major camera matrix.
   */
  public double[] getCameraMatrix() {
    return Arrays.copyOf(cameraMatrix, cameraMatrix.length);
  }

  /**
   * Returns a copy of the OpenCV distortion coefficients.
   *
   * @return Copy of distortion coefficients.
   */
  public double[] getDistortion() {
    return Arrays.copyOf(distortion, distortion.length);
  }
}
