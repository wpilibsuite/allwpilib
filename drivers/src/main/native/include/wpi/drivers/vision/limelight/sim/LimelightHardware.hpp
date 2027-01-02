// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string_view>

#include "wpi/units/angle.hpp"
#include "wpi/units/frequency.hpp"

namespace wpi::limelight::sim {

/**
 * Camera hardware presets and custom camera definitions for the simulation.
 * Each preset carries an idealized calibration derived from the camera
 * firmware's default calibration for that model: the model's focal length and
 * radial distortion at the processing resolution, with a centered principal
 * point and zero tangential distortion, plus a nominal frame rate. The
 * simulation projects tags with this calibration and reports it in the results
 * envelope.
 */
class LimelightHardware {
 public:
  /**
   * Creates a custom distortion-free pinhole camera from resolution, horizontal
   * field of view, and frame rate.
   *
   * @param widthPixels Processing resolution width in pixels (must be
   * positive).
   * @param heightPixels Processing resolution height in pixels (must be
   * positive).
   * @param horizontalFov Horizontal field of view (must be in (0, 180) deg).
   * @param frameRate Nominal frame rate (must be positive).
   * @throws std::invalid_argument if any parameter is out of range.
   */
  LimelightHardware(int widthPixels, int heightPixels,
                    wpi::units::degree_t horizontalFov,
                    wpi::units::hertz_t frameRate)
      : LimelightHardware(
            "Custom", 0, widthPixels, heightPixels, frameRate, false,
            PinholeMatrix(widthPixels, heightPixels, horizontalFov.value()),
            std::array<double, 5>{0.0, 0.0, 0.0, 0.0, 0.0}) {}

  /**
   * Creates a custom calibrated camera with an explicit 3x3 OpenCV camera
   * matrix and 5-element distortion vector.
   *
   * @param widthPixels Processing resolution width in pixels (must be
   * positive).
   * @param heightPixels Processing resolution height in pixels (must be
   * positive).
   * @param frameRate Nominal frame rate (must be positive).
   * @param cameraMatrix 3x3 row-major camera matrix.
   * @param distortion OpenCV distortion coefficients [k1, k2, p1, p2, k3].
   * @param hasIMU True if the camera has a built-in IMU.
   * @param hardwareType Hardware type number reported in the results envelope.
   * @throws std::invalid_argument if dimensions or frame rate are non-positive.
   */
  constexpr LimelightHardware(int widthPixels, int heightPixels,
                              wpi::units::hertz_t frameRate,
                              std::array<double, 9> cameraMatrix,
                              std::array<double, 5> distortion,
                              bool hasIMU = false, int hardwareType = 0)
      : LimelightHardware("Custom", hardwareType, widthPixels, heightPixels,
                          frameRate, hasIMU, cameraMatrix, distortion) {}
  /** Limelight 3. */
  static const LimelightHardware LIMELIGHT_3;
  /** Limelight 3A. */
  static const LimelightHardware LIMELIGHT_3A;
  /** Limelight 3G. */
  static const LimelightHardware LIMELIGHT_3G;
  /** Limelight 4. */
  static const LimelightHardware LIMELIGHT_4;
  /** Limelight 2+. */
  static const LimelightHardware LIMELIGHT_2_PLUS;
  /** Arducam OV9281 USB on a Systemcore USB port. */
  static const LimelightHardware ARDUCAM_OV9281_USB;
  /** Arducam OV9782 / goBILDA Global on a Systemcore USB port. */
  static const LimelightHardware ARDUCAM_OV9782_GOBILDA_GLOBAL;
  /** Arducam OV2311 USB on a Systemcore USB port. */
  static const LimelightHardware ARDUCAM_OV2311_USB;
  /** Innomaker OV9281 USB on a Systemcore USB port. */
  static const LimelightHardware INNOMAKER_OV9281_USB;
  /** Logitech C930 on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_C930;
  /** Logitech C270 (720P, Model B) on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_C270_720P_MODEL_B;
  /** Logitech C270 (960p, Model A) on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_C270_960P_MODEL_A;
  /** Logi C270 HD (720p, Model C) on a Systemcore USB port. */
  static const LimelightHardware LOGI_C270_HD_720P_MODEL_C;
  /** Logitech C310 on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_C310;
  /** Logitech C920 on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_C920;
  /** Logitech Brio 101 on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_BRIO_101;
  /** Logitech Brio 100 on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_BRIO_100;
  /** NexiGo N60 FHD on a Systemcore USB port. */
  static const LimelightHardware NEXIGO_N60_FHD;
  /** Logitech C922 Pro Stream on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_C922_PRO_STREAM;
  /** Logitech 1080P Pro Stream on a Systemcore USB port. */
  static const LimelightHardware LOGITECH_1080P_PRO_STREAM;
  /** Waveshare OV9281 USB on a Systemcore USB port. */
  static const LimelightHardware WAVESHARE_OV9281_USB;
  /** UC60 / goBILDA Rolling on a Systemcore USB port. */
  static const LimelightHardware UC60_GOBILDA_ROLLING;
  /** ThriftyBot ThriftyCam on a Systemcore USB port. */
  static const LimelightHardware THRIFTYBOT_THRIFTYCAM;
  /** ThriftyBot ThriftiestCam on a Systemcore USB port. */
  static const LimelightHardware THRIFTYBOT_THRIFTIESTCAM;
  /** Microsoft LifeCam HD-3000 on a Systemcore USB port. */
  static const LimelightHardware MICROSOFT_LIFECAM_HD_3000;
  /** Sony PS3 Eye on a Systemcore USB port. */
  static const LimelightHardware SONY_PS3_EYE;

  /** @return Human-readable camera name. */
  constexpr std::string_view GetLabel() const { return m_label; }

  /** @return Hardware type number reported in the results envelope. */
  constexpr int GetHardwareType() const { return m_hardwareType; }

  /** @return Processing resolution width in pixels. */
  constexpr int GetWidthPixels() const { return m_widthPixels; }

  /** @return Processing resolution height in pixels. */
  constexpr int GetHeightPixels() const { return m_heightPixels; }

  /** @return Nominal frame rate. */
  constexpr wpi::units::hertz_t GetFrameRate() const { return m_frameRate; }

  /** @return True if this camera has a built-in IMU. */
  constexpr bool HasIMU() const { return m_imu; }

  /** @return 3x3 row-major camera matrix at the processing resolution. */
  constexpr const std::array<double, 9>& GetCameraMatrix() const {
    return m_cameraMatrix;
  }

  /** @return OpenCV distortion coefficients [k1, k2, p1, p2, k3]. */
  constexpr const std::array<double, 5>& GetDistortion() const {
    return m_distortion;
  }

 private:
  static std::array<double, 9> PinholeMatrix(int widthPixels, int heightPixels,
                                             double horizontalFovDegrees) {
    if (widthPixels <= 0 || heightPixels <= 0) {
      throw std::invalid_argument("Camera resolution must be positive");
    }
    if (horizontalFovDegrees <= 0.0 || horizontalFovDegrees >= 180.0) {
      throw std::invalid_argument(
          "Horizontal FOV must be between 0 and 180 degrees");
    }
    double focal =
        (0.5 * widthPixels) /
        std::tan((horizontalFovDegrees * std::numbers::pi / 180.0) / 2.0);
    double cx = 0.5 * widthPixels - 0.5;
    double cy = 0.5 * heightPixels - 0.5;
    return {focal, 0.0, cx, 0.0, focal, cy, 0.0, 0.0, 1.0};
  }

  constexpr LimelightHardware(std::string_view label, int hardwareType,
                              int widthPixels, int heightPixels,
                              wpi::units::hertz_t frameRate, bool imu,
                              std::array<double, 9> cameraMatrix,
                              std::array<double, 5> distortion)
      : m_label(label),
        m_hardwareType(hardwareType),
        m_widthPixels(widthPixels),
        m_heightPixels(heightPixels),
        m_frameRate(frameRate),
        m_imu(imu),
        m_cameraMatrix(cameraMatrix),
        m_distortion(distortion) {
    if (widthPixels <= 0 || heightPixels <= 0) {
      throw std::invalid_argument("Camera resolution must be positive");
    }
    if (frameRate.value() <= 0.0) {
      throw std::invalid_argument("Camera frame rate must be positive");
    }
  }

  std::string_view m_label;
  int m_hardwareType;
  int m_widthPixels;
  int m_heightPixels;
  wpi::units::hertz_t m_frameRate;
  bool m_imu;
  std::array<double, 9> m_cameraMatrix;
  std::array<double, 5> m_distortion;
};

inline constexpr LimelightHardware LimelightHardware::LIMELIGHT_3{
    "Limelight 3",
    4,
    1280,
    960,
    wpi::units::hertz_t{90.0},
    false,
    {1038.04, 0, 639.5, 0, 1038.04, 479.5, 0, 0, 1},
    {0.186092, -0.623505, 0, 0, 0.618679}};

inline constexpr LimelightHardware LimelightHardware::LIMELIGHT_3A{
    "Limelight 3A",
    7,
    1280,
    960,
    wpi::units::hertz_t{50.0},
    false,
    {1222.42, 0, 639.5, 0, 1222.42, 479.5, 0, 0, 1},
    {0.177168, -0.457341, 0, 0, 0.178259}};

inline constexpr LimelightHardware LimelightHardware::LIMELIGHT_3G{
    "Limelight 3G",
    8,
    1280,
    800,
    wpi::units::hertz_t{120.0},
    false,
    {733.73, 0, 639.5, 0, 733.73, 399.5, 0, 0, 1},
    {0.133086, -0.211367, 0, 0, 0.0562197}};

inline constexpr LimelightHardware LimelightHardware::LIMELIGHT_4{
    "Limelight 4",
    6,
    1280,
    800,
    wpi::units::hertz_t{120.0},
    true,
    {733.73, 0, 639.5, 0, 733.73, 399.5, 0, 0, 1},
    {0.133086, -0.211367, 0, 0, 0.0562197}};

inline constexpr LimelightHardware LimelightHardware::LIMELIGHT_2_PLUS{
    "Limelight 2+",
    2,
    1280,
    960,
    wpi::units::hertz_t{90.0},
    false,
    {1038.04, 0, 639.5, 0, 1038.04, 479.5, 0, 0, 1},
    {0.186092, -0.623505, 0, 0, 0.618679}};

inline constexpr LimelightHardware LimelightHardware::ARDUCAM_OV9281_USB{
    "Arducam OV9281 USB",
    11,
    1280,
    800,
    wpi::units::hertz_t{100.0},
    false,
    {911.63, 0, 639.5, 0, 911.63, 399.5, 0, 0, 1},
    {0.0572282, -0.0807053, 0, 0, 0.00562735}};

inline constexpr LimelightHardware
    LimelightHardware::ARDUCAM_OV9782_GOBILDA_GLOBAL{
        "Arducam OV9782 / goBILDA Global",
        11,
        1280,
        800,
        wpi::units::hertz_t{30.0},
        false,
        {909.96, 0, 639.5, 0, 909.96, 399.5, 0, 0, 1},
        {0.0429258, -0.0716939, 0, 0, 0.0351366}};

inline constexpr LimelightHardware LimelightHardware::ARDUCAM_OV2311_USB{
    "Arducam OV2311 USB",
    11,
    1600,
    1200,
    wpi::units::hertz_t{30.0},
    false,
    {909.56, 0, 799.5, 0, 909.56, 599.5, 0, 0, 1},
    {0.0524869, -0.0838425, 0, 0, 0.0261757}};

inline constexpr LimelightHardware LimelightHardware::INNOMAKER_OV9281_USB{
    "Innomaker OV9281 USB",
    11,
    1280,
    800,
    wpi::units::hertz_t{30.0},
    false,
    {911.63, 0, 639.5, 0, 911.63, 399.5, 0, 0, 1},
    {0.0572282, -0.0807053, 0, 0, 0.00562735}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_C930{
    "Logitech C930",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {764.91, 0, 639.5, 0, 764.91, 359.5, 0, 0, 1},
    {0.102846, -0.246179, 0, 0, 0.115151}};

inline constexpr LimelightHardware
    LimelightHardware::LOGITECH_C270_720P_MODEL_B{
        "Logitech C270 (720P, Model B)",
        11,
        1280,
        720,
        wpi::units::hertz_t{30.0},
        false,
        {1017.97, 0, 639.5, 0, 1017.97, 359.5, 0, 0, 1},
        {0.150353, -0.395398, 0, 0, 0.295397}};

inline constexpr LimelightHardware
    LimelightHardware::LOGITECH_C270_960P_MODEL_A{
        "Logitech C270 (960p, Model A)",
        11,
        1280,
        960,
        wpi::units::hertz_t{30.0},
        false,
        {1414.91, 0, 639.5, 0, 1414.91, 479.5, 0, 0, 1},
        {-0.00772438, 1.01085, 0, 0, -3.44199}};

inline constexpr LimelightHardware LimelightHardware::LOGI_C270_HD_720P_MODEL_C{
    "Logi C270 HD (720p, Model C)",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {1017.97, 0, 639.5, 0, 1017.97, 359.5, 0, 0, 1},
    {0.150353, -0.395398, 0, 0, 0.295397}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_C310{
    "Logitech C310",
    11,
    1280,
    960,
    wpi::units::hertz_t{30.0},
    false,
    {1428.71, 0, 639.5, 0, 1428.71, 479.5, 0, 0, 1},
    {0.0128236, 0.973018, 0, 0, -3.77275}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_C920{
    "Logitech C920",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {943.79, 0, 639.5, 0, 943.79, 359.5, 0, 0, 1},
    {0.0461102, -0.205109, 0, 0, 0.180565}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_BRIO_101{
    "Logitech Brio 101",
    11,
    1920,
    1080,
    wpi::units::hertz_t{30.0},
    false,
    {1976.24, 0, 959.5, 0, 1976.24, 539.5, 0, 0, 1},
    {0.134246, -0.435181, 0, 0, 0.0251572}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_BRIO_100{
    "Logitech Brio 100",
    11,
    1920,
    1080,
    wpi::units::hertz_t{30.0},
    false,
    {1976.24, 0, 959.5, 0, 1976.24, 539.5, 0, 0, 1},
    {0.134246, -0.435181, 0, 0, 0.0251572}};

inline constexpr LimelightHardware LimelightHardware::NEXIGO_N60_FHD{
    "NexiGo N60 FHD",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {984.63, 0, 639.5, 0, 984.63, 359.5, 0, 0, 1},
    {-0.368234, 0.140131, 0, 0, -0.0292}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_C922_PRO_STREAM{
    "Logitech C922 Pro Stream",
    11,
    640,
    480,
    wpi::units::hertz_t{30.0},
    false,
    {631.57, 0, 319.5, 0, 631.57, 239.5, 0, 0, 1},
    {0.0462719, -0.278088, 0, 0, 0.442558}};

inline constexpr LimelightHardware LimelightHardware::LOGITECH_1080P_PRO_STREAM{
    "Logitech 1080P Pro Stream",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {952.65, 0, 639.5, 0, 952.65, 359.5, 0, 0, 1},
    {0.0483612, -0.216756, 0, 0, 0.214917}};

inline constexpr LimelightHardware LimelightHardware::WAVESHARE_OV9281_USB{
    "Waveshare OV9281 USB",
    11,
    1280,
    720,
    wpi::units::hertz_t{60.0},
    false,
    {553.43, 0, 639.5, 0, 553.43, 359.5, 0, 0, 1},
    {-0.0828276, 0.106575, 0, 0, -0.0520991}};

inline constexpr LimelightHardware LimelightHardware::UC60_GOBILDA_ROLLING{
    "UC60 / goBILDA Rolling",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {959.79, 0, 639.5, 0, 959.79, 359.5, 0, 0, 1},
    {0.108022, -0.27471, 0, 0, 0.180799}};

inline constexpr LimelightHardware LimelightHardware::THRIFTYBOT_THRIFTYCAM{
    "ThriftyBot ThriftyCam",
    11,
    1600,
    1304,
    wpi::units::hertz_t{60.0},
    false,
    {1377.29, 0, 799.5, 0, 1377.29, 651.5, 0, 0, 1},
    {-0.0170546, -0.0354667, 0, 0, 0.0650215}};

inline constexpr LimelightHardware LimelightHardware::THRIFTYBOT_THRIFTIESTCAM{
    "ThriftyBot ThriftiestCam",
    11,
    1280,
    800,
    wpi::units::hertz_t{120.0},
    false,
    {738.16, 0, 639.5, 0, 738.16, 399.5, 0, 0, 1},
    {0.123602, -0.200682, 0, 0, 0.0551351}};

inline constexpr LimelightHardware LimelightHardware::MICROSOFT_LIFECAM_HD_3000{
    "Microsoft LifeCam HD-3000",
    11,
    1280,
    720,
    wpi::units::hertz_t{30.0},
    false,
    {1117.93, 0, 639.5, 0, 1117.93, 359.5, 0, 0, 1},
    {0.159433, -1.21423, 0, 0, 2.27954}};

inline constexpr LimelightHardware LimelightHardware::SONY_PS3_EYE{
    "Sony PS3 Eye",
    11,
    640,
    480,
    wpi::units::hertz_t{30.0},
    false,
    {543.34, 0, 319.5, 0, 543.34, 239.5, 0, 0, 1},
    {-0.112718, 0.183095, 0, 0, -0.0740009}};

}  // namespace wpi::limelight::sim
