// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/ws_core/WSProvider_Systemcore.hpp"

#include "wpi/hal/simulation/SystemcoreData.h"

#define REGISTER(halsim, jsonid, ctype, haltype)                             \
  HALSIM_RegisterSystemcore##halsim##Callback(                               \
      [](const char* name, void* param, const struct HAL_Value* value) {     \
        static_cast<HALSimWSProviderSystemcore*>(param)->ProcessHalCallback( \
            wpi::util::json::object(                                         \
                jsonid, static_cast<ctype>(value->data.v_##haltype)));       \
      },                                                                     \
      this, true)

namespace wpilibws {

void HALSimWSProviderSystemcore::Initialize(WSRegisterFunc webRegisterFunc) {
  CreateSingleProvider<HALSimWSProviderSystemcore>("Systemcore",
                                                   webRegisterFunc);
}

HALSimWSProviderSystemcore::~HALSimWSProviderSystemcore() {
  DoCancelCallbacks();
}

void HALSimWSProviderSystemcore::RegisterCallbacks() {
  m_vinVoltageCbKey = REGISTER(VInVoltage, ">vin_voltage", double, double);

  m_3v3VoltageCbKey = REGISTER(UserVoltage3V3, ">3v3_voltage", double, double);
  m_3v3CurrentCbKey = REGISTER(UserCurrent3V3, ">3v3_current", double, double);
  m_3v3ActiveCbKey = REGISTER(UserActive3V3, ">3v3_active", bool, boolean);
  m_3v3FaultsCbKey = REGISTER(UserFaults3V3, ">3v3_faults", int32_t, int);
}

void HALSimWSProviderSystemcore::CancelCallbacks() {
  DoCancelCallbacks();
}

void HALSimWSProviderSystemcore::DoCancelCallbacks() {
  HALSIM_CancelSystemcoreVInVoltageCallback(m_vinVoltageCbKey);

  HALSIM_CancelSystemcoreUserVoltage3V3Callback(m_3v3VoltageCbKey);
  HALSIM_CancelSystemcoreUserCurrent3V3Callback(m_3v3CurrentCbKey);
  HALSIM_CancelSystemcoreUserActive3V3Callback(m_3v3ActiveCbKey);
  HALSIM_CancelSystemcoreUserFaults3V3Callback(m_3v3FaultsCbKey);

  m_vinVoltageCbKey = 0;
  m_3v3ActiveCbKey = 0;
  m_3v3CurrentCbKey = 0;
  m_3v3FaultsCbKey = 0;
  m_3v3VoltageCbKey = 0;
}

void HALSimWSProviderSystemcore::OnNetValueChanged(
    const wpi::util::json& json) {
  if (auto val = json.lookup(">vin_voltage"); val && val->is_number()) {
    HALSIM_SetSystemcoreVInVoltage(val->get_number());
  }
  if (auto val = json.lookup(">3v3_voltage"); val && val->is_number()) {
    HALSIM_SetSystemcoreUserVoltage3V3(val->get_number());
  }
  if (auto val = json.lookup(">3v3_current"); val && val->is_number()) {
    HALSIM_SetSystemcoreUserCurrent3V3(val->get_number());
  }
  if (auto val = json.lookup(">3v3_active"); val && val->is_bool()) {
    HALSIM_SetSystemcoreUserActive3V3(val->get_bool());
  }
  if (auto val = json.lookup(">3v3_faults"); val && val->is_number()) {
    HALSIM_SetSystemcoreUserFaults3V3(val->get_number());
  }
}

}  // namespace wpilibws
