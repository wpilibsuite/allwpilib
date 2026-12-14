// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

#include "wpi/util/SymbolExports.hpp"

namespace wpi::limelight {

/** Shared .fmap field map for Limelight::SetSharedMap(). */
class WPILIB_DLLEXPORT FieldMap {
 public:
  /**
   * Wraps .fmap contents, validating against Limelight::MAX_SHARED_MAP_BYTES.
   *
   * @param contents The .fmap field map file contents.
   * @return The wrapped field map.
   * @throws std::invalid_argument if contents is empty or exceeds
   *         Limelight::MAX_SHARED_MAP_BYTES bytes.
   */
  static FieldMap FromString(std::string_view contents);

  /**
   * Loads an .fmap file relative to the robot deploy directory (adds .fmap if
   * omitted).
   *
   * @param deployRelativePath Relative path in the deploy directory.
   * @return Loaded field map.
   * @throws std::invalid_argument if the path is empty or absolute, or the
   *         file is empty or exceeds Limelight::MAX_SHARED_MAP_BYTES bytes.
   * @throws std::runtime_error if the file cannot be read.
   */
  static FieldMap FromDeployDirectory(std::string_view deployRelativePath);

  /** @return The field map file contents. */
  std::string_view GetContents() const { return m_contents; }

  /** @return The field map's size in bytes. */
  size_t GetSizeBytes() const { return m_contents.size(); }

 private:
  friend class Limelight;
  explicit FieldMap(std::string contents) : m_contents(std::move(contents)) {}
  std::string m_contents;
};

}  // namespace wpi::limelight
