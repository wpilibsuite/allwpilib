// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "IMUSimGui.hpp"

#include <stdint.h>

#include <memory>
#include <numbers>

#include "wpi/glass/DataSource.hpp"
#include "wpi/glass/hardware/IMU.hpp"
#include "wpi/hal/simulation/IMUData.h"
#include "wpi/halsim/gui/HALSimGui.hpp"

using namespace halsimgui;

namespace {
constexpr double RAD_PER_DEG = std::numbers::pi / 180.0;

/**
 * Data source for an IMU value. The HAL uses radians, but the GUI displays
 * degrees, so values are divided by unitsPerDisplayUnit before being stored.
 */
class IMUSource : public wpi::glass::DoubleSource {
 public:
  using RegisterFn = int32_t (*)(HAL_NotifyCallback, void*, HAL_Bool);
  using CancelFn = void (*)(int32_t);

  IMUSource(const char* id, RegisterFn registerCallback, CancelFn cancel,
            double unitsPerDisplayUnit)
      : DoubleSource{id},
        m_cancel{cancel},
        m_unitsPerDisplayUnit{unitsPerDisplayUnit},
        m_callback{registerCallback(CallbackFunc, this, true)} {}

  ~IMUSource() override {
    if (m_callback != 0) {
      m_cancel(m_callback);
    }
  }

 private:
  static void CallbackFunc(const char*, void* param, const HAL_Value* value) {
    if (value->type == HAL_DOUBLE) {
      auto self = static_cast<IMUSource*>(param);
      self->SetValue(value->data.v_double / self->m_unitsPerDisplayUnit);
    }
  }

  CancelFn m_cancel;
  double m_unitsPerDisplayUnit;
  int32_t m_callback;
};

#define IMU_VALUE(NAME, ID, SCALE)                               \
 public:                                                         \
  wpi::glass::DoubleSource* Get##NAME##Data() override {         \
    return &m_data##NAME;                                        \
  }                                                              \
  void Set##NAME(double val) override {                          \
    HALSIM_SetIMU##NAME(val * SCALE);                            \
  }                                                              \
                                                                 \
 private:                                                        \
  IMUSource m_data##NAME{ID, HALSIM_RegisterIMU##NAME##Callback, \
                         HALSIM_CancelIMU##NAME##Callback, SCALE};

class IMUSimModel : public wpi::glass::IMUModel {
 public:
  void Update() override {}
  bool Exists() override { return true; }

  IMU_VALUE(Yaw, "IMU Yaw", RAD_PER_DEG)
  IMU_VALUE(AngleX, "IMU Angle X", RAD_PER_DEG)
  IMU_VALUE(AngleY, "IMU Angle Y", RAD_PER_DEG)
  IMU_VALUE(AngleZ, "IMU Angle Z", RAD_PER_DEG)
  IMU_VALUE(GyroRateX, "IMU Gyro Rate X", RAD_PER_DEG)
  IMU_VALUE(GyroRateY, "IMU Gyro Rate Y", RAD_PER_DEG)
  IMU_VALUE(GyroRateZ, "IMU Gyro Rate Z", RAD_PER_DEG)
  IMU_VALUE(AccelX, "IMU Accel X", 1.0)
  IMU_VALUE(AccelY, "IMU Accel Y", 1.0)
  IMU_VALUE(AccelZ, "IMU Accel Z", 1.0)
};
}  // namespace

void IMUSimGui::Initialize() {
  HALSimGui::halProvider->Register(
      "Onboard IMU", [] { return true; },
      [] { return std::make_unique<IMUSimModel>(); },
      [](wpi::glass::Window* win, wpi::glass::Model* model) {
        win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
        win->SetDefaultPos(350, 130);
        return wpi::glass::MakeFunctionView(
            [=] { DisplayIMU(static_cast<IMUSimModel*>(model)); });
      });
}
