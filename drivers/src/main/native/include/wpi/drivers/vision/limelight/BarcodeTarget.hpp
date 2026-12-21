// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string>

#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
namespace wpi::limelight {

/**
 * A barcode/QR code target.
 */
struct BarcodeTarget : public LimelightTarget {
  /** Barcode family (e.g. "QRCODE") */
  std::string family;
  /** Decoded barcode data string */
  std::string data;
};

}  // namespace wpi::limelight
