// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/estimator/SwerveDrivePoseEstimator.hpp"

#include "wpi/util/SymbolExports.hpp"

namespace wpi::math {

template class EXPORT_TEMPLATE_DEFINE(WPILIB_DLLEXPORT)
    SwerveDrivePoseEstimator<4>;

}  // namespace wpi::math

int wpi::math::detail::IncrementAndGetSwerveDrivePoseEstimatorInstances() {
  static int instances = 0;
  return ++instances;
}
