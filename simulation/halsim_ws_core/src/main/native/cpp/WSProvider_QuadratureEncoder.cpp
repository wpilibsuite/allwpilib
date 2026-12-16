// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/ws_core/WSProvider_QuadratureEncoder.hpp"

#include "wpi/hal/Ports.h"
#include "wpi/hal/simulation/QuadratureEncoderData.h"

#define REGISTER(halsim, jsonid, ctype, haltype)                         \
  HALSIM_RegisterQuadratureEncoder##halsim##Callback(                    \
      m_channel,                                                         \
      [](const char* name, void* param, const struct HAL_Value* value) { \
        static_cast<HALSimWSProviderQuadratureEncoder*>(param)           \
            ->ProcessHalCallback(wpi::util::json::object(                \
                jsonid, static_cast<ctype>(value->data.v_##haltype)));   \
      },                                                                 \
      this, true)

namespace wpilibws {

void HALSimWSProviderQuadratureEncoder::Initialize(
    WSRegisterFunc webRegisterFunc) {
  // The HAL WebSocket protocol identifies quadrature encoders as "Encoder".
  CreateProviders<HALSimWSProviderQuadratureEncoder>(
      "Encoder", HAL_GetNumQuadratureEncoders(), webRegisterFunc);
}

HALSimWSProviderQuadratureEncoder::~HALSimWSProviderQuadratureEncoder() {
  DoCancelCallbacks();
}

void HALSimWSProviderQuadratureEncoder::RegisterCallbacks() {
  // Special case for initialization since we will need to send
  // the digital channels down the line as well
  m_initCbKey = HALSIM_RegisterQuadratureEncoderInitializedCallback(
      m_channel,
      [](const char* name, void* param, const struct HAL_Value* value) {
        auto provider = static_cast<HALSimWSProviderQuadratureEncoder*>(param);
        bool init = static_cast<bool>(value->data.v_boolean);

        auto payload = wpi::util::json::object("<init", init);

        if (init) {
          payload["<channel_a"] = HALSIM_GetQuadratureEncoderDigitalChannelA(
              provider->GetChannel());
          payload["<channel_b"] = HALSIM_GetQuadratureEncoderDigitalChannelB(
              provider->GetChannel());
        }

        provider->ProcessHalCallback(payload);
      },
      this, true);
  m_countCbKey = HALSIM_RegisterQuadratureEncoderCountCallback(
      m_channel,
      [](const char* name, void* param, const struct HAL_Value* value) {
        auto provider = static_cast<HALSimWSProviderQuadratureEncoder*>(param);
        provider->ProcessHalCallback(wpi::util::json::object(
            ">count",
            static_cast<int32_t>(value->data.v_int + provider->m_countOffset)));
      },
      this, true);
  m_rateCbKey = REGISTER(Rate, ">rate", double, double);
  m_resetCbKey = HALSIM_RegisterQuadratureEncoderResetCallback(
      m_channel,
      [](const char* name, void* param, const struct HAL_Value* value) {
        auto provider = static_cast<HALSimWSProviderQuadratureEncoder*>(param);
        bool reset = static_cast<bool>(value->data.v_boolean);
        if (reset) {
          provider->m_countOffset +=
              HALSIM_GetQuadratureEncoderCount(provider->m_channel);
        }
      },
      this, true);
  m_reverseDirectionCbKey =
      REGISTER(ReverseDirection, "<reverse_direction", bool, boolean);
}

void HALSimWSProviderQuadratureEncoder::CancelCallbacks() {
  DoCancelCallbacks();
}

void HALSimWSProviderQuadratureEncoder::DoCancelCallbacks() {
  HALSIM_CancelQuadratureEncoderInitializedCallback(m_channel, m_initCbKey);
  HALSIM_CancelQuadratureEncoderCountCallback(m_channel, m_countCbKey);
  HALSIM_CancelQuadratureEncoderRateCallback(m_channel, m_rateCbKey);
  HALSIM_CancelQuadratureEncoderResetCallback(m_channel, m_resetCbKey);
  HALSIM_CancelQuadratureEncoderReverseDirectionCallback(
      m_channel, m_reverseDirectionCbKey);

  m_initCbKey = 0;
  m_countCbKey = 0;
  m_rateCbKey = 0;
  m_resetCbKey = 0;
  m_reverseDirectionCbKey = 0;
}

void HALSimWSProviderQuadratureEncoder::OnNetValueChanged(
    const wpi::util::json& json) {
  if (auto val = json.lookup(">count"); val && val->is_int()) {
    HALSIM_SetQuadratureEncoderCount(m_channel, val->get_int() - m_countOffset);
  }
  if (auto val = json.lookup(">rate"); val && val->is_number()) {
    HALSIM_SetQuadratureEncoderRate(m_channel, val->get_number());
  } else if (auto val = json.lookup(">period"); val && val->is_number()) {
    // Compatibility with older clients such as HALSim XRP, which send the
    // period between encoder pulses instead of the current rate field.
    HALSIM_SetQuadratureEncoderRate(
        m_channel, HALSIM_GetQuadratureEncoderDistancePerPulse(m_channel) /
                       val->get_number());
  }
}

}  // namespace wpilibws
