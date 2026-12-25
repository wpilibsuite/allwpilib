// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/glass/hardware/IMU.hpp"

#include <imgui.h>

#include "wpi/glass/Context.hpp"
#include "wpi/glass/DataSource.hpp"

using namespace wpi::glass;

static void DisplayValue(IMUModel* model, const char* label, DoubleSource* data,
                         void (IMUModel::*set)(double)) {
  if (!data) {
    return;
  }
  double val = data->GetValue();
  if (data->InputDouble(
          label, &val, 0, 0, "%.4f",
          model->IsReadOnly() ? ImGuiInputTextFlags_ReadOnly : 0)) {
    (model->*set)(val);
  }
}

void wpi::glass::DisplayIMU(IMUModel* model) {
  ImGui::PushItemWidth(ImGui::GetFontSize() * 8);

  DisplayValue(model, "Yaw (deg)", model->GetYawData(), &IMUModel::SetYaw);

  if (CollapsingHeader("Angles", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::PushID("Angles");
    DisplayValue(model, "X (deg)", model->GetAngleXData(),
                 &IMUModel::SetAngleX);
    DisplayValue(model, "Y (deg)", model->GetAngleYData(),
                 &IMUModel::SetAngleY);
    DisplayValue(model, "Z (deg)", model->GetAngleZData(),
                 &IMUModel::SetAngleZ);
    ImGui::PopID();
  }

  if (CollapsingHeader("Angular Rates", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::PushID("Angular Rates");
    DisplayValue(model, "X (deg/s)", model->GetGyroRateXData(),
                 &IMUModel::SetGyroRateX);
    DisplayValue(model, "Y (deg/s)", model->GetGyroRateYData(),
                 &IMUModel::SetGyroRateY);
    DisplayValue(model, "Z (deg/s)", model->GetGyroRateZData(),
                 &IMUModel::SetGyroRateZ);
    ImGui::PopID();
  }

  if (CollapsingHeader("Accelerations", ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::PushID("Accelerations");
    DisplayValue(model, "X (m/s\u00b2)", model->GetAccelXData(),
                 &IMUModel::SetAccelX);
    DisplayValue(model, "Y (m/s\u00b2)", model->GetAccelYData(),
                 &IMUModel::SetAccelY);
    DisplayValue(model, "Z (m/s\u00b2)", model->GetAccelZData(),
                 &IMUModel::SetAccelZ);
    ImGui::PopID();
  }

  ImGui::PopItemWidth();
}
