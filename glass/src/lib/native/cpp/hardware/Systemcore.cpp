// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/glass/hardware/Systemcore.hpp"

#include <imgui.h>

#include "wpi/glass/Context.hpp"
#include "wpi/glass/DataSource.hpp"

using namespace wpi::glass;

static void DisplayRail(SystemcoreRailModel& rail, const char* name) {
  if (CollapsingHeader(name)) {
    ImGui::PushID(name);
    if (auto data = rail.GetVoltageData()) {
      double val = data->GetValue();
      if (data->InputDouble("Voltage (V)", &val)) {
        rail.SetVoltage(val);
      }
    }

    if (auto data = rail.GetCurrentData()) {
      double val = data->GetValue();
      if (data->InputDouble("Current (A)", &val)) {
        rail.SetCurrent(val);
      }
    }

    if (auto data = rail.GetActiveData()) {
      static const char* options[] = {"inactive", "active"};
      int val = data->GetValue() ? 1 : 0;
      if (data->Combo("Active", &val, options, 2)) {
        rail.SetActive(val);
      }
    }

    if (auto data = rail.GetFaultsData()) {
      int val = data->GetValue();
      if (data->InputInt("Faults", &val)) {
        rail.SetFaults(val);
      }
    }
    ImGui::PopID();
  }
}

void wpi::glass::DisplaySystemcore(SystemcoreModel* model) {
  ImGui::PushItemWidth(ImGui::GetFontSize() * 8);

  if (CollapsingHeader("Systemcore Input")) {
    ImGui::PushID("Systemcore Input");
    if (auto data = model->GetVInVoltageData()) {
      double val = data->GetValue();
      if (data->InputDouble("Voltage (V)", &val)) {
        model->SetVInVoltage(val);
      }
    }
    ImGui::PopID();
  }

  if (auto rail = model->GetUser3V3Rail()) {
    DisplayRail(*rail, "3.3V Rail");
  }

  if (CollapsingHeader("Brownout Thresholds")) {
    ImGui::PushID("Brownout Thresholds");
    if (auto data = model->GetBrownoutVoltage()) {
      double val = data->GetValue();
      if (data->InputDouble("Brownout Voltage (V)", &val)) {
        model->SetBrownoutVoltage(val);
      }
    }
    if (auto data = model->GetBrownoutRecoveryVoltage()) {
      double val = data->GetValue();
      if (data->InputDouble("Recovery Voltage (V)", &val)) {
        model->SetBrownoutRecoveryVoltage(val);
      }
    }
    ImGui::PopID();
  }

  if (CollapsingHeader("CAN Bus Modes")) {
    ImGui::PushID("CAN Bus Modes");
    static const char* options[] = {"unknown", "classic", "FD 5M", "other"};
    static const char* labels[] = {"CAN S0", "CAN S1", "CAN S2", "CAN S3",
                                   "CAN S4"};
    for (int i = 0; i < IM_ARRAYSIZE(labels); i++) {
      if (auto data = model->GetCANBusModeData(i)) {
        int val = data->GetValue();
        if (data->Combo(labels[i], &val, options, IM_ARRAYSIZE(options))) {
          model->SetCANBusMode(i, val);
        }
      }
    }
    ImGui::PopID();
  }

  ImGui::PopItemWidth();
}
