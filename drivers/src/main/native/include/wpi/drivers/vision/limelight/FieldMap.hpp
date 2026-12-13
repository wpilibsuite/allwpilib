// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "wpi/drivers/vision/limelight/LoadStatus.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::limelight {

/** Shared .fmap field map for Limelight::SetSharedMap(). */
class WPILIB_DLLEXPORT FieldMap {
 public:
  /**
   * Wraps .fmap contents. Checks the Limelight::MAX_SHARED_MAP_BYTES size cap
   * one time.
   *
   * @param contents The .fmap field map file contents
   * @return The wrapped field map. Not valid when the contents are empty or
   *         too large
   */
  static FieldMap FromString(std::string_view contents);

  /**
   * Loads an .fmap file relative to the robot deploy directory (adds .fmap if
   * omitted).
   */
  static FieldMap FromDeployDirectory(std::string_view deployRelativePath);

  /** @return True if this holds a usable field map */
  bool IsValid() const { return m_status == LoadStatus::OK; }

  /** @return Why this field map is or is not usable */
  LoadStatus GetLoadStatus() const { return m_status; }

  /** @return The field map file contents, or an empty string when this
   *         instance is not valid. */
  std::string_view GetContents() const { return m_contents; }

  /** @return The field map's size in bytes, or 0 when invalid */
  size_t GetSizeBytes() const { return m_contents.size(); }

 private:
  friend class Limelight;
  std::string m_contents;
  LoadStatus m_status = LoadStatus::NO_CONTENTS;
};

}  // namespace wpi::limelight
