// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi::glass {
class QuadratureEncodersModel;
}  // namespace wpi::glass

namespace halsimgui {

class QuadratureEncoderSimGui {
 public:
  static void Initialize();
  static wpi::glass::QuadratureEncodersModel& GetQuadratureEncodersModel();
};

}  // namespace halsimgui
