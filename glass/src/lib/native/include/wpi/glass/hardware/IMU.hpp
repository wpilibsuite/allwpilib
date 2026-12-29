// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/glass/Model.hpp"

namespace wpi::glass {

class DoubleSource;

/**
 * Model for a 3-axis IMU. Angles are in degrees, angular rates are in degrees
 * per second, and accelerations are in meters per second squared.
 */
class IMUModel : public Model {
 public:
  virtual DoubleSource* GetYawData() = 0;

  virtual DoubleSource* GetAngleXData() = 0;
  virtual DoubleSource* GetAngleYData() = 0;
  virtual DoubleSource* GetAngleZData() = 0;

  virtual DoubleSource* GetGyroRateXData() = 0;
  virtual DoubleSource* GetGyroRateYData() = 0;
  virtual DoubleSource* GetGyroRateZData() = 0;

  virtual DoubleSource* GetAccelXData() = 0;
  virtual DoubleSource* GetAccelYData() = 0;
  virtual DoubleSource* GetAccelZData() = 0;

  virtual void SetYaw(double val) = 0;

  virtual void SetAngleX(double val) = 0;
  virtual void SetAngleY(double val) = 0;
  virtual void SetAngleZ(double val) = 0;

  virtual void SetGyroRateX(double val) = 0;
  virtual void SetGyroRateY(double val) = 0;
  virtual void SetGyroRateZ(double val) = 0;

  virtual void SetAccelX(double val) = 0;
  virtual void SetAccelY(double val) = 0;
  virtual void SetAccelZ(double val) = 0;
};

void DisplayIMU(IMUModel* model);

}  // namespace wpi::glass
