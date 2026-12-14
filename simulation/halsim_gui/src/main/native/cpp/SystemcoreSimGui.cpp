// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "SystemcoreSimGui.hpp"

#include <memory>
#include <vector>

#include "wpi/glass/hardware/Systemcore.hpp"
#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/halsim/gui/HALDataSource.hpp"
#include "wpi/halsim/gui/HALSimGui.hpp"

using namespace halsimgui;

namespace {
HALSIMGUI_DATASOURCE_DOUBLE(SystemcoreVInVoltage, "Rio Input Voltage");
HALSIMGUI_DATASOURCE_DOUBLE(SystemcoreUserVoltage3V3, "Rio 3.3V Voltage");
HALSIMGUI_DATASOURCE_DOUBLE(SystemcoreUserCurrent3V3, "Rio 3.3V Current");
HALSIMGUI_DATASOURCE_BOOLEAN(SystemcoreUserActive3V3, "Rio 3.3V Active");
HALSIMGUI_DATASOURCE_INT(SystemcoreUserFaults3V3, "Rio 3.3V Faults");
HALSIMGUI_DATASOURCE_DOUBLE(SystemcoreBrownoutVoltage, "Rio Brownout Voltage");
HALSIMGUI_DATASOURCE_DOUBLE(SystemcoreBrownoutRecoveryVoltage,
                            "Rio Brownout Recovery Voltage");
HALSIMGUI_DATASOURCE_INDEXED(SystemcoreCANBusMode, "CAN Bus Mode", ENUM,
                             Integer, enum);

constexpr int NUM_CAN_BUS_MODES = 5;

class SystemcoreUser3V3RailSimModel : public wpi::glass::SystemcoreRailModel {
 public:
  void Update() override {}
  bool Exists() override { return true; }
  wpi::glass::DoubleSource* GetVoltageData() override { return &m_voltage; }
  wpi::glass::DoubleSource* GetCurrentData() override { return &m_current; }
  wpi::glass::BooleanSource* GetActiveData() override { return &m_active; }
  wpi::glass::IntegerSource* GetFaultsData() override { return &m_faults; }

  void SetVoltage(double val) override {
    HALSIM_SetSystemcoreUserVoltage3V3(val);
  }
  void SetCurrent(double val) override {
    HALSIM_SetSystemcoreUserCurrent3V3(val);
  }
  void SetActive(bool val) override { HALSIM_SetSystemcoreUserActive3V3(val); }
  void SetFaults(int val) override { HALSIM_SetSystemcoreUserFaults3V3(val); }

 private:
  SystemcoreUserVoltage3V3Source m_voltage;
  SystemcoreUserCurrent3V3Source m_current;
  SystemcoreUserActive3V3Source m_active;
  SystemcoreUserFaults3V3Source m_faults;
};

class SystemcoreSimModel : public wpi::glass::SystemcoreModel {
 public:
  SystemcoreSimModel() {
    for (int i = 0; i < NUM_CAN_BUS_MODES; i++) {
      m_canBusModes.emplace_back(
          std::make_unique<SystemcoreCANBusModeSource>(i));
    }
  }

  void Update() override {}

  bool Exists() override { return true; }

  wpi::glass::SystemcoreRailModel* GetUser3V3Rail() override {
    return &m_user3V3Rail;
  }

  wpi::glass::DoubleSource* GetVInVoltageData() override {
    return &m_vInVoltage;
  }
  wpi::glass::DoubleSource* GetBrownoutVoltage() override {
    return &m_brownoutVoltage;
  }
  wpi::glass::DoubleSource* GetBrownoutRecoveryVoltage() override {
    return &m_brownoutRecoveryVoltage;
  }
  wpi::glass::IntegerSource* GetCANBusModeData(int busId) override {
    return busId >= 0 && busId < NUM_CAN_BUS_MODES ? m_canBusModes[busId].get()
                                                   : nullptr;
  }

  void SetVInVoltage(double val) override {
    HALSIM_SetSystemcoreVInVoltage(val);
  }
  void SetBrownoutVoltage(double val) override {
    HALSIM_SetSystemcoreBrownoutVoltage(val);
  }
  void SetBrownoutRecoveryVoltage(double val) override {
    HALSIM_SetSystemcoreBrownoutRecoveryVoltage(val);
  }
  void SetCANBusMode(int busId, int val) override {
    HALSIM_SetSystemcoreCANBusMode(busId, static_cast<HAL_CANBusMode>(val));
  }

 private:
  SystemcoreVInVoltageSource m_vInVoltage;
  SystemcoreUser3V3RailSimModel m_user3V3Rail;
  SystemcoreBrownoutVoltageSource m_brownoutVoltage;
  SystemcoreBrownoutRecoveryVoltageSource m_brownoutRecoveryVoltage;
  std::vector<std::unique_ptr<SystemcoreCANBusModeSource>> m_canBusModes;
};
}  // namespace

void SystemcoreSimGui::Initialize() {
  HALSimGui::halProvider->Register(
      "Systemcore", [] { return true; },
      [] { return std::make_unique<SystemcoreSimModel>(); },
      [](wpi::glass::Window* win, wpi::glass::Model* model) {
        win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
        win->SetDefaultPos(5, 125);
        return wpi::glass::MakeFunctionView([=] {
          DisplaySystemcore(static_cast<SystemcoreSimModel*>(model));
        });
      });
}
