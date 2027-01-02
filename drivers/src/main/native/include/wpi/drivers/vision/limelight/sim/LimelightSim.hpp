// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "wpi/drivers/vision/limelight/FieldMap.hpp"
#include "wpi/drivers/vision/limelight/Limelight.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfiguration.hpp"
#include "wpi/drivers/vision/limelight/sim/LimelightHardware.hpp"
#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/telemetry/TelemetryLoggable.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/frequency.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::limelight::sim {

/**
 * Simulated Limelight camera for desktop simulation. Publishes real
 * `results_msgpack` envelopes and reads the same NetworkTables control keys as
 * a physical camera. 3D poses use right-handed NWU, pixel coordinates use
 * top-left origin, and `tx`/`ty` use the centered Limelight optical frame (+tx
 * right, +ty up). Timing uses WPILib's simulated NetworkTables/HAL clock, so
 * `wpi::sim::PauseTiming()` and `wpi::sim::StepTiming()` advance frames
 * deterministically. Only AprilTag pipelines are simulated; other pipeline
 * types report no targets.
 */
class WPILIB_DLLEXPORT LimelightSim : public wpi::telemetry::TelemetryLoggable {
 public:
  /** Field coordinate origin used by Update() and LogTelemetry(). */
  enum class Origin {
    /** WPI Blue alliance origin (default). */
    WPIBLUE,
    /** WPI Red alliance origin. */
    WPIRED,
    /** Field-center origin. */
    CENTERED
  };

  /** Creates a simulated camera matching an existing Limelight instance. */
  LimelightSim(const Limelight& camera, const LimelightHardware& hardware);

  /** Creates a simulated camera by NetworkTables name. */
  LimelightSim(std::string_view name, const LimelightHardware& hardware);

  LimelightSim(const LimelightSim&) = delete;
  LimelightSim& operator=(const LimelightSim&) = delete;
  LimelightSim(LimelightSim&&) noexcept;
  LimelightSim& operator=(LimelightSim&&) noexcept;
  ~LimelightSim() override;

  /** Sets the field map directly (used when no shared map is published). */
  LimelightSim& WithFieldMap(const FieldMap& map);

  /** Sets the camera pose in robot space (used when robot code does not publish
   * one). */
  LimelightSim& WithCameraPose(const wpi::math::Pose3d& pose);

  /** Assigns a pipeline configuration to an index (0-9). */
  LimelightSim& WithPipeline(int index, const PipelineConfiguration& config);

  /** Clears any pipeline assignment at the given index (0-9). */
  LimelightSim& ClearPipeline(int index);

  /** Seeds the random number generator for repeatable runs. */
  LimelightSim& WithSeed(uint64_t seed);

  /** Sets maximum AprilTag detection range (default 8 m). */
  LimelightSim& WithMaxRange(wpi::units::meter_t distance);

  /** Sets maximum tag viewing angle from tag normal (default 75 deg). */
  LimelightSim& WithMaxViewAngle(wpi::units::degree_t angle);

  /** Sets corner detection noise standard deviation in pixels (default 0.25; 0
   * = exact). */
  LimelightSim& WithPixelNoise(double pixels);

  /** Sets the capture latency range (default 4-8 ms). */
  LimelightSim& WithCaptureLatency(wpi::units::millisecond_t minLatency,
                                   wpi::units::millisecond_t maxLatency);

  /** Sets the targeting latency range (default 10-25 ms). */
  LimelightSim& WithTargetingLatency(wpi::units::millisecond_t minLatency,
                                     wpi::units::millisecond_t maxLatency);

  /** Overrides the hardware preset's nominal frame rate. */
  LimelightSim& WithFrameRate(wpi::units::hertz_t framesPerSecond);

  /** Simulates random camera disconnections (off by default). */
  LimelightSim& WithDisconnections(wpi::units::hertz_t disconnectsPerSecond,
                                   wpi::units::second_t reconnectDuration);

  /** Sets whether this simulated camera is connected. While disconnected,
   *  Update() stops publishing frames. */
  void SetConnected(bool connected);

  /**
   * Sets the field coordinate origin used by Update() and LogTelemetry()
   * (default Origin::WPIBLUE).
   */
  LimelightSim& WithOrigin(Origin origin);

  /**
   * Sets the telemetry path used by LogTelemetry() (default
   * `limelight_sim/<name>`).
   *
   * @throws std::invalid_argument if path is empty.
   */
  LimelightSim& WithTelemetryPath(std::string_view path);

  /** Logs this simulator to WPILib Telemetry under its configured telemetry
   *  path. */
  void LogTelemetry() const;

  /** Logs visualization topics to the given telemetry table. */
  void LogTo(wpi::telemetry::TelemetryTable& table) const override;

  /** Advances the simulation with the true 2D robot pose in the configured
   * Origin (default Origin::WPIBLUE). */
  void Update(const wpi::math::Pose2d& robotPose);

  /** Advances the simulation with the true 3D robot pose in the configured
   * Origin (default Origin::WPIBLUE). */
  void Update(const wpi::math::Pose3d& robotPose);

  /** Returns the tag IDs visible in the most recent simulated frame. */
  const std::vector<int>& GetVisibleTagIds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

}  // namespace wpi::limelight::sim
