// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "wpi/drivers/vision/limelight/BarcodeTarget.hpp"
#include "wpi/drivers/vision/limelight/CameraIntrinsics.hpp"
#include "wpi/drivers/vision/limelight/ClassifierTarget.hpp"
#include "wpi/drivers/vision/limelight/CounterTarget.hpp"
#include "wpi/drivers/vision/limelight/DetectorTarget.hpp"
#include "wpi/drivers/vision/limelight/FiducialTarget.hpp"
#include "wpi/drivers/vision/limelight/HardwareData.hpp"
#include "wpi/drivers/vision/limelight/IMUData.hpp"
#include "wpi/drivers/vision/limelight/IMUMode.hpp"
#include "wpi/drivers/vision/limelight/LimelightResults.hpp"
#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
#include "wpi/drivers/vision/limelight/OCRTarget.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfigurationOverrideState.hpp"
#include "wpi/drivers/vision/limelight/RetroTarget.hpp"
#include "wpi/drivers/vision/limelight/RewindData.hpp"
#include "wpi/drivers/vision/limelight/RobotOrientationData.hpp"
#include "wpi/drivers/vision/limelight/SharedMapState.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Quaternion.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/power.hpp"
#include "wpi/units/temperature.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/mpack.h"

namespace wpi::limelight::detail {

struct Decoder {
  static int64_t FloatToInt64(double value) {
    constexpr double kMin = -9223372036854775808.0;
    constexpr double kMaxExclusive = 9223372036854775808.0;
    if (!std::isfinite(value)) {
      return 0;
    }
    if (value < kMin) {
      return std::numeric_limits<int64_t>::min();
    }
    if (value >= kMaxExclusive) {
      return std::numeric_limits<int64_t>::max();
    }
    return static_cast<int64_t>(value);
  }

  static bool IsNumeric(mpack::mpack_node_t node) {
    switch (mpack::mpack_node_type(node)) {
      case mpack::mpack_type_int:
      case mpack::mpack_type_uint:
      case mpack::mpack_type_float:
      case mpack::mpack_type_double:
        return true;
      default:
        return false;
    }
  }

  static std::string_view ReadStringView(mpack::mpack_node_t node) {
    if (mpack::mpack_node_type(node) != mpack::mpack_type_str) {
      return {};
    }
    const char* data = mpack::mpack_node_str(node);
    size_t len = mpack::mpack_node_strlen(node);
    return data ? std::string_view{data, len} : std::string_view{};
  }

  static std::string ReadString(mpack::mpack_node_t node) {
    return std::string{ReadStringView(node)};
  }

  static int64_t ReadLong(mpack::mpack_node_t node) {
    switch (mpack::mpack_node_type(node)) {
      case mpack::mpack_type_int:
        return mpack::mpack_node_i64(node);
      case mpack::mpack_type_uint:
        return static_cast<int64_t>(mpack::mpack_node_u64(node));
      case mpack::mpack_type_bool:
        return mpack::mpack_node_bool(node) ? 1 : 0;
      case mpack::mpack_type_float:
        return FloatToInt64(mpack::mpack_node_float_strict(node));
      case mpack::mpack_type_double:
        return FloatToInt64(mpack::mpack_node_double_strict(node));
      default:
        return 0;
    }
  }

  static double ReadDouble(mpack::mpack_node_t node) {
    switch (mpack::mpack_node_type(node)) {
      case mpack::mpack_type_double:
        return mpack::mpack_node_double_strict(node);
      case mpack::mpack_type_float:
        return mpack::mpack_node_float_strict(node);
      case mpack::mpack_type_int:
        return static_cast<double>(mpack::mpack_node_i64(node));
      case mpack::mpack_type_uint:
        return static_cast<double>(mpack::mpack_node_u64(node));
      case mpack::mpack_type_bool:
        return mpack::mpack_node_bool(node) ? 1.0 : 0.0;
      default:
        return 0.0;
    }
  }

  static std::array<double, 6> ReadStdDevArray(mpack::mpack_node_t node) {
    std::array<double, 6> out{};
    if (mpack::mpack_node_type(node) != mpack::mpack_type_array ||
        mpack::mpack_node_array_length(node) < 6) {
      return out;
    }
    for (size_t i = 0; i < 6; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(node, i);
      if (!IsNumeric(elem)) {
        out.fill(0.0);
        return out;
      }
      out[i] = ReadDouble(elem);
    }
    return out;
  }

  static wpi::math::Pose3d ReadPose3d(mpack::mpack_node_t node) {
    std::array<double, 6> raw = ReadStdDevArray(node);
    if (raw[0] == 0 && raw[1] == 0 && raw[2] == 0 && raw[3] == 0 &&
        raw[4] == 0 && raw[5] == 0) {
      return wpi::math::Pose3d{};
    }
    return wpi::math::Pose3d{
        wpi::math::Translation3d{wpi::units::meter_t{raw[0]},
                                 wpi::units::meter_t{raw[1]},
                                 wpi::units::meter_t{raw[2]}},
        wpi::math::Rotation3d{wpi::units::degree_t{raw[3]},
                              wpi::units::degree_t{raw[4]},
                              wpi::units::degree_t{raw[5]}}};
  }

  static std::vector<double> ReadDoubleArray(mpack::mpack_node_t node) {
    std::vector<double> out;
    if (mpack::mpack_node_type(node) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(node);
    out.reserve(n);
    for (size_t i = 0; i < n; i++) {
      out.push_back(ReadDouble(mpack::mpack_node_array_at(node, i)));
    }
    return out;
  }

  static std::vector<std::vector<double>> ReadPointArray(
      mpack::mpack_node_t node) {
    std::vector<std::vector<double>> out;
    if (mpack::mpack_node_type(node) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(node);
    out.reserve(n);
    for (size_t i = 0; i < n; i++) {
      out.push_back(ReadDoubleArray(mpack::mpack_node_array_at(node, i)));
    }
    return out;
  }

  static IMUMode IMUModeFromNT(int value) {
    switch (value) {
      case 0:
        return IMUMode::EXTERNAL;
      case 1:
        return IMUMode::EXTERNAL_SEED_INTERNAL;
      case 2:
        return IMUMode::INTERNAL;
      case 3:
        return IMUMode::INTERNAL_MT1_ASSIST;
      case 4:
        return IMUMode::INTERNAL_EXTERNAL_ASSIST;
      default:
        return IMUMode::UNKNOWN;
    }
  }

  static PipelineConfigurationOverrideState
  ParsePipelineConfigurationOverrideState(std::string_view s) {
    if (s == "off") {
      return PipelineConfigurationOverrideState::OFF;
    }
    if (s == "active") {
      return PipelineConfigurationOverrideState::ACTIVE;
    }
    if (s == "forcedOff") {
      return PipelineConfigurationOverrideState::FORCED_OFF;
    }
    if (s == "noString") {
      return PipelineConfigurationOverrideState::NO_STRING;
    }
    if (s == "parseError") {
      return PipelineConfigurationOverrideState::PARSE_ERROR;
    }
    return PipelineConfigurationOverrideState::UNKNOWN;
  }

  static SharedMapState ParseSharedMapState(std::string_view s) {
    if (s == "off") {
      return SharedMapState::OFF;
    }
    if (s == "active") {
      return SharedMapState::ACTIVE;
    }
    if (s == "parseError") {
      return SharedMapState::PARSE_ERROR;
    }
    return SharedMapState::UNKNOWN;
  }

  static bool DecodeCommonTargetKey(LimelightTarget& target,
                                    std::string_view key,
                                    mpack::mpack_node_t val) {
    if (key == "tx") {
      target.tx = wpi::units::degree_t{ReadDouble(val)};
    } else if (key == "ty") {
      target.ty = wpi::units::degree_t{ReadDouble(val)};
    } else if (key == "tx_nocross") {
      target.txNoCrosshair = wpi::units::degree_t{ReadDouble(val)};
    } else if (key == "ty_nocross") {
      target.tyNoCrosshair = wpi::units::degree_t{ReadDouble(val)};
    } else if (key == "txp") {
      target.txPixels = ReadDouble(val);
    } else if (key == "typ") {
      target.tyPixels = ReadDouble(val);
    } else if (key == "ta") {
      target.targetAreaPercent = ReadDouble(val);
    } else if (key == "pts") {
      target.corners = ReadPointArray(val);
    } else {
      return false;
    }
    return true;
  }

  static std::vector<RetroTarget> DecodeRetroTargets(mpack::mpack_node_t arr) {
    std::vector<RetroTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      RetroTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (DecodeCommonTargetKey(t, key, val)) {
          continue;
        }
        if (key == "t6c_ts") {
          t.cameraPoseTargetSpace = ReadPose3d(val);
        } else if (key == "t6t_cs") {
          t.targetPoseCameraSpace = ReadPose3d(val);
        } else if (key == "t6t_rs") {
          t.targetPoseRobotSpace = ReadPose3d(val);
        } else if (key == "t6r_ts") {
          t.robotPoseTargetSpace = ReadPose3d(val);
        } else if (key == "t6r_fs") {
          t.robotPoseFieldSpace = ReadPose3d(val);
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static std::vector<FiducialTarget> DecodeFiducialTargets(
      mpack::mpack_node_t arr) {
    std::vector<FiducialTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      FiducialTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (DecodeCommonTargetKey(t, key, val)) {
          continue;
        }
        if (key == "fID") {
          t.fiducialId = static_cast<int>(ReadLong(val));
        } else if (key == "fam") {
          t.family = ReadString(val);
        } else if (key == "skew") {
          t.skew = ReadDoubleArray(val);
        } else if (key == "ambig") {
          t.ambiguity = ReadDouble(val);
        } else if (key == "fielded") {
          t.fielded = ReadLong(val) != 0;
        } else if (key == "cnoise") {
          t.cornerNoisePixels = ReadDouble(val);
        } else if (key == "cnoise_n") {
          t.cornerNoiseFrameCount = static_cast<int>(ReadLong(val));
        } else if (key == "tiltsig") {
          t.tiltSigma = wpi::units::degree_t{ReadDouble(val)};
        } else if (key == "t6c_ts") {
          t.cameraPoseTargetSpace = ReadPose3d(val);
        } else if (key == "t6t_cs") {
          t.targetPoseCameraSpace = ReadPose3d(val);
        } else if (key == "t6t_rs") {
          t.targetPoseRobotSpace = ReadPose3d(val);
        } else if (key == "t6r_ts") {
          t.robotPoseTargetSpace = ReadPose3d(val);
        } else if (key == "t6r_fs") {
          t.robotPoseFieldSpace = ReadPose3d(val);
        } else if (key == "t6r_fs_orb") {
          t.robotPoseFieldSpaceMT2 = ReadPose3d(val);
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static std::vector<DetectorTarget> DecodeDetectorTargets(
      mpack::mpack_node_t arr) {
    std::vector<DetectorTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      DetectorTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (DecodeCommonTargetKey(t, key, val)) {
          continue;
        }
        if (key == "classID") {
          t.classId = static_cast<int>(ReadLong(val));
        } else if (key == "class") {
          t.className = ReadString(val);
        } else if (key == "conf") {
          t.confidence = ReadDouble(val);
        } else if (key == "tID") {
          t.trackId = static_cast<int>(ReadLong(val));
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static std::vector<ClassifierTarget> DecodeClassifierTargets(
      mpack::mpack_node_t arr) {
    std::vector<ClassifierTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      ClassifierTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (key == "classID") {
          t.classId = static_cast<int>(ReadLong(val));
        } else if (key == "class") {
          t.className = ReadString(val);
        } else if (key == "conf") {
          t.confidence = ReadDouble(val);
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static std::vector<BarcodeTarget> DecodeBarcodeTargets(
      mpack::mpack_node_t arr) {
    std::vector<BarcodeTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      BarcodeTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (DecodeCommonTargetKey(t, key, val)) {
          continue;
        }
        if (key == "fam") {
          t.family = ReadString(val);
        } else if (key == "data") {
          t.data = ReadString(val);
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static std::vector<CounterTarget> DecodeCounterTargets(
      mpack::mpack_node_t arr) {
    std::vector<CounterTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      CounterTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (key == "classID") {
          t.classId = static_cast<int>(ReadLong(val));
        } else if (key == "class") {
          t.className = ReadString(val);
        } else if (key == "count") {
          t.count = static_cast<int>(ReadLong(val));
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static std::vector<OCRTarget> DecodeOCRTargets(mpack::mpack_node_t arr) {
    std::vector<OCRTarget> out;
    if (mpack::mpack_node_type(arr) != mpack::mpack_type_array) {
      return out;
    }
    size_t n = mpack::mpack_node_array_length(arr);
    for (size_t i = 0; i < n; i++) {
      mpack::mpack_node_t elem = mpack::mpack_node_array_at(arr, i);
      if (mpack::mpack_node_type(elem) != mpack::mpack_type_map) {
        continue;
      }
      OCRTarget t;
      size_t fields = mpack::mpack_node_map_count(elem);
      for (size_t f = 0; f < fields; f++) {
        std::string_view key =
            ReadStringView(mpack::mpack_node_map_key_at(elem, f));
        mpack::mpack_node_t val = mpack::mpack_node_map_value_at(elem, f);
        if (key == "valid") {
          t.valid = ReadLong(val) != 0;
        } else if (key == "regionId") {
          t.regionId = static_cast<int>(ReadLong(val));
        } else if (key == "text") {
          t.text = ReadString(val);
        } else if (key == "confidence") {
          t.confidence = ReadDouble(val);
        } else if (key == "numericValue") {
          t.numericValue = ReadDouble(val);
        } else if (key == "hasNumericValue") {
          t.hasNumericValue = ReadLong(val) != 0;
        } else if (key == "digitCount") {
          t.digitCount = static_cast<int>(ReadLong(val));
        } else if (key == "unit") {
          t.unit = ReadString(val);
        } else if (key == "isCounter") {
          t.isCounter = ReadLong(val) != 0;
        } else if (key == "ratePerMin") {
          t.ratePerMin = ReadDouble(val);
        } else if (key == "alarmState") {
          t.alarmState = static_cast<int>(ReadLong(val));
        } else if (key == "alarmString") {
          t.alarmString = ReadString(val);
        } else if (key == "bbox") {
          t.boundingBox = ReadDoubleArray(val);
        } else if (key == "processingTimeMs") {
          t.processingTime = wpi::units::millisecond_t{ReadDouble(val)};
        }
      }
      out.push_back(std::move(t));
    }
    return out;
  }

  static void DecodeIMU(mpack::mpack_node_t map, IMUData& imu) {
    if (mpack::mpack_node_type(map) != mpack::mpack_type_map) {
      return;
    }
    size_t n = mpack::mpack_node_map_count(map);
    for (size_t i = 0; i < n; i++) {
      std::string_view key =
          ReadStringView(mpack::mpack_node_map_key_at(map, i));
      mpack::mpack_node_t val = mpack::mpack_node_map_value_at(map, i);
      if (key == "quat") {
        std::vector<double> q = ReadDoubleArray(val);
        if (q.size() >= 4) {
          imu.quaternion = wpi::math::Quaternion{q[0], q[1], q[2], q[3]};
        }
      } else if (key == "yaw_offset") {
        imu.yawOffset = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "data") {
        std::vector<double> d = ReadDoubleArray(val);
        if (d.size() >= 10) {
          imu.robotYaw = wpi::units::degree_t{d[0]};
          imu.roll = wpi::units::degree_t{d[1]};
          imu.pitch = wpi::units::degree_t{d[2]};
          imu.yaw = wpi::units::degree_t{d[3]};
          imu.gyroX = wpi::units::degrees_per_second_t{d[4]};
          imu.gyroY = wpi::units::degrees_per_second_t{d[5]};
          imu.gyroZ = wpi::units::degrees_per_second_t{d[6]};
          imu.accelX = d[7];
          imu.accelY = d[8];
          imu.accelZ = d[9];
        }
      }
    }
  }

  static void DecodeHardware(mpack::mpack_node_t map, HardwareData& hw) {
    if (mpack::mpack_node_type(map) != mpack::mpack_type_map) {
      return;
    }
    size_t n = mpack::mpack_node_map_count(map);
    for (size_t i = 0; i < n; i++) {
      std::string_view key =
          ReadStringView(mpack::mpack_node_map_key_at(map, i));
      mpack::mpack_node_t val = mpack::mpack_node_map_value_at(map, i);
      if (key == "temp") {
        hw.cpuTemp = wpi::units::celsius_t{ReadDouble(val)};
      } else if (key == "cpu") {
        hw.cpuUsagePercent = ReadDouble(val);
      } else if (key == "ram") {
        hw.ramUsagePercent = ReadDouble(val);
      } else if (key == "fps") {
        hw.fps = ReadDouble(val);
      } else if (key == "dfree") {
        hw.diskFreeMB = ReadLong(val);
      } else if (key == "dtot") {
        hw.diskTotalMB = ReadLong(val);
      } else if (key == "cid") {
        hw.cameraId = ReadString(val);
      } else if (key == "hailo" &&
                 mpack::mpack_node_type(val) == mpack::mpack_type_map) {
        size_t m = mpack::mpack_node_map_count(val);
        for (size_t j = 0; j < m; j++) {
          std::string_view hkey =
              ReadStringView(mpack::mpack_node_map_key_at(val, j));
          mpack::mpack_node_t hval = mpack::mpack_node_map_value_at(val, j);
          if (hkey == "present") {
            hw.accelPresent = ReadLong(hval) != 0;
          } else if (hkey == "type") {
            hw.accelType = ReadString(hval);
          } else if (hkey == "temp") {
            hw.accelTemp = wpi::units::celsius_t{ReadDouble(hval)};
          } else if (hkey == "power") {
            hw.accelPower = wpi::units::watt_t{ReadDouble(hval)};
          } else if (hkey == "throttle") {
            hw.accelThrottling = ReadLong(hval) != 0;
          }
        }
      }
    }
  }

  static void DecodeRewind(mpack::mpack_node_t map, RewindData& rw) {
    if (mpack::mpack_node_type(map) != mpack::mpack_type_map) {
      return;
    }
    size_t n = mpack::mpack_node_map_count(map);
    for (size_t i = 0; i < n; i++) {
      std::string_view key =
          ReadStringView(mpack::mpack_node_map_key_at(map, i));
      mpack::mpack_node_t val = mpack::mpack_node_map_value_at(map, i);
      if (key == "enabled") {
        rw.enabled = ReadLong(val) != 0;
      } else if (key == "storedSeconds") {
        rw.stored = wpi::units::second_t{ReadDouble(val)};
      } else if (key == "frameCount") {
        rw.frameCount = ReadLong(val);
      } else if (key == "bufferUsage") {
        rw.bufferUsage = ReadDouble(val);
      } else if (key == "flushing") {
        rw.flushing = ReadLong(val) != 0;
      } else if (key == "latpen") {
        rw.latencyPenalty = wpi::units::microsecond_t{
            static_cast<double>(static_cast<int>(ReadLong(val)))};
      }
    }
  }

  static void DecodeIntrinsics(mpack::mpack_node_t map,
                               CameraIntrinsics& intrinsics) {
    if (mpack::mpack_node_type(map) != mpack::mpack_type_map) {
      return;
    }
    size_t n = mpack::mpack_node_map_count(map);
    for (size_t i = 0; i < n; i++) {
      std::string_view key =
          ReadStringView(mpack::mpack_node_map_key_at(map, i));
      mpack::mpack_node_t val = mpack::mpack_node_map_value_at(map, i);
      if (key == "customcal") {
        intrinsics.customCalibration = ReadLong(val) != 0;
      } else if (key == "hfov") {
        intrinsics.hfov = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "vfov") {
        intrinsics.vfov = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "resw") {
        intrinsics.resolutionWidthPixels = ReadDouble(val);
      } else if (key == "resh") {
        intrinsics.resolutionHeightPixels = ReadDouble(val);
      } else if (key == "cameramatrix") {
        intrinsics.cameraMatrix = ReadDoubleArray(val);
      } else if (key == "distcoeffs") {
        intrinsics.distortionCoefficients = ReadDoubleArray(val);
      }
    }
  }

  static void DecodeBotOrientation(mpack::mpack_node_t map,
                                   RobotOrientationData& bo) {
    if (mpack::mpack_node_type(map) != mpack::mpack_type_map) {
      return;
    }
    size_t n = mpack::mpack_node_map_count(map);
    for (size_t i = 0; i < n; i++) {
      std::string_view key =
          ReadStringView(mpack::mpack_node_map_key_at(map, i));
      mpack::mpack_node_t val = mpack::mpack_node_map_value_at(map, i);
      if (key == "imumode") {
        bo.imuMode = IMUModeFromNT(static_cast<int>(ReadLong(val)));
      } else if (key == "alpha") {
        bo.alpha = ReadDouble(val);
      } else if (key == "interpbotyaw") {
        bo.interpolatedYaw = wpi::units::degree_t{ReadDouble(val)};
      }
    }
  }

  static void DecodeResults(std::span<const uint8_t> envelope,
                            LimelightResults& out) {
    if (envelope.empty()) {
      out.error = "llmsgpack decode error: empty envelope";
      return;
    }
    mpack::mpack_tree_t tree;
    mpack::mpack_tree_init_data(
        &tree, reinterpret_cast<const char*>(envelope.data()), envelope.size());
    struct Guard {
      mpack::mpack_tree_t* t;
      ~Guard() { mpack::mpack_tree_destroy(t); }
    } guard{&tree};

    mpack::mpack_tree_set_limits(&tree, envelope.size(), envelope.size() + 1);
    mpack::mpack_tree_parse(&tree);
    if (mpack::mpack_error_t err = mpack::mpack_tree_error(&tree);
        err != mpack::mpack_ok) {
      out.error = std::string{"llmsgpack decode error: "} +
                  mpack::mpack_error_to_string(err);
      return;
    }

    mpack::mpack_node_t root = mpack::mpack_tree_root(&tree);
    if (mpack::mpack_node_type(root) != mpack::mpack_type_map) {
      out.error = "llmsgpack decode error: expected map root";
      return;
    }

    size_t n = mpack::mpack_node_map_count(root);
    for (size_t i = 0; i < n; i++) {
      std::string_view key =
          ReadStringView(mpack::mpack_node_map_key_at(root, i));
      mpack::mpack_node_t val = mpack::mpack_node_map_value_at(root, i);
      if (key == "v") {
        out.valid = ReadLong(val) != 0;
      } else if (key == "ts") {
        out.timestamp = wpi::units::millisecond_t{ReadDouble(val)};
      } else if (key == "ts_us") {
        out.timestampMicros = ReadLong(val);
      } else if (key == "ts_sys") {
        out.systemTimestampMicros = ReadLong(val);
      } else if (key == "ts_nt") {
        out.ntTimestampMicros = ReadLong(val);
      } else if (key == "fidx") {
        out.frameIndex = ReadLong(val);
      } else if (key == "tl") {
        out.targetingLatency = wpi::units::millisecond_t{ReadDouble(val)};
      } else if (key == "cl") {
        out.captureLatency = wpi::units::millisecond_t{ReadDouble(val)};
      } else if (key == "pID") {
        out.pipelineIndex = static_cast<int>(ReadLong(val));
      } else if (key == "pTYPE") {
        out.pipelineType = ReadString(val);
      } else if (key == "focus_metric") {
        out.focusMetric = ReadDouble(val);
      } else if (key == "stdev_mt1") {
        out.stdDevsMT1 = ReadStdDevArray(val);
      } else if (key == "stdev_mt2") {
        out.stdDevsMT2 = ReadStdDevArray(val);
      } else if (key == "botpose") {
        out.robotPoseMT1 = ReadPose3d(val);
      } else if (key == "botpose_wpired") {
        out.robotPoseMT1WpiRed = ReadPose3d(val);
      } else if (key == "botpose_wpiblue") {
        out.robotPoseMT1WpiBlue = ReadPose3d(val);
      } else if (key == "botpose_orb") {
        out.robotPoseMT2 = ReadPose3d(val);
      } else if (key == "botpose_orb_wpired") {
        out.robotPoseMT2WpiRed = ReadPose3d(val);
      } else if (key == "botpose_orb_wpiblue") {
        out.robotPoseMT2WpiBlue = ReadPose3d(val);
      } else if (key == "botpose_tagcount") {
        out.reportedTagCount = static_cast<int>(ReadLong(val));
      } else if (key == "botpose_span") {
        out.tagSpan = wpi::units::meter_t{ReadDouble(val)};
      } else if (key == "botpose_avgdist") {
        out.avgTagDistance = wpi::units::meter_t{ReadDouble(val)};
      } else if (key == "botpose_avgarea") {
        out.avgTagAreaPercent = ReadDouble(val);
      } else if (key == "t6c_rs") {
        out.cameraPoseRobotSpace = ReadPose3d(val);
      } else if (key == "PythonOut") {
        out.pythonOutput = ReadDoubleArray(val);
      } else if (key == "tx") {
        out.tx = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "ty") {
        out.ty = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "txnc") {
        out.txNoCrosshair = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "tync") {
        out.tyNoCrosshair = wpi::units::degree_t{ReadDouble(val)};
      } else if (key == "ta") {
        out.targetAreaPercent = ReadDouble(val);
      } else if (key == "tdist") {
        out.targetDistance = wpi::units::meter_t{ReadDouble(val)};
      } else if (key == "Retro") {
        out.retroTargets = DecodeRetroTargets(val);
      } else if (key == "Fiducial") {
        out.fiducialTargets = DecodeFiducialTargets(val);
      } else if (key == "Detector") {
        out.detectorTargets = DecodeDetectorTargets(val);
      } else if (key == "Classifier") {
        out.classifierTargets = DecodeClassifierTargets(val);
      } else if (key == "ClassifierRejected") {
        out.classifierTargetsRejected = DecodeClassifierTargets(val);
      } else if (key == "Barcode") {
        out.barcodeTargets = DecodeBarcodeTargets(val);
      } else if (key == "Counter") {
        out.counterTargets = DecodeCounterTargets(val);
      } else if (key == "OCR") {
        out.ocrTargets = DecodeOCRTargets(val);
      } else if (key == "imu") {
        DecodeIMU(val, out.imu);
      } else if (key == "hw") {
        DecodeHardware(val, out.hardware);
      } else if (key == "rewind") {
        DecodeRewind(val, out.rewind);
      } else if (key == "botorient") {
        DecodeBotOrientation(val, out.robotOrientation);
      } else if (key == "intrinsics") {
        DecodeIntrinsics(val, out.intrinsics);
      } else if (key == "imgsrc") {
        out.imageSource = static_cast<int>(ReadLong(val));
      } else if (key == "hwtype") {
        out.hardwareType = static_cast<int>(ReadLong(val));
      } else if (key == "uirefresh") {
        out.uiRefresh = static_cast<int>(ReadLong(val));
      } else if (key == "ignorent") {
        out.ignoreNT = ReadLong(val) != 0;
      } else if (key == "ntconnected") {
        out.ntConnected = ReadLong(val) != 0;
      } else if (key == "codepipeline") {
        out.pipelineConfigurationOverrideActive = ReadLong(val) != 0;
      } else if (key == "codepipelinestate") {
        out.pipelineConfigurationOverrideState =
            ParsePipelineConfigurationOverrideState(ReadStringView(val));
      } else if (key == "codemap") {
        out.sharedMapActive = ReadLong(val) != 0;
      } else if (key == "codemapstate") {
        out.sharedMapState = ParseSharedMapState(ReadStringView(val));
      }
    }
  }
};

}  // namespace wpi::limelight::detail
