// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "QuadratureEncoderSimGui.hpp"

#include <stdint.h>

#include <format>
#include <memory>
#include <string_view>
#include <vector>

#include "wpi/glass/DataSource.hpp"
#include "wpi/glass/hardware/QuadratureEncoder.hpp"
#include "wpi/hal/Ports.h"
#include "wpi/hal/simulation/QuadratureEncoderData.h"
#include "wpi/hal/simulation/SimDeviceData.h"
#include "wpi/halsim/gui/HALSimGui.hpp"

using namespace halsimgui;

namespace {

class QuadratureEncoderSimModel : public wpi::glass::QuadratureEncoderModel {
 public:
  QuadratureEncoderSimModel(std::string_view id, int32_t index, int channelA,
                            int channelB)
      : m_distancePerPulse(std::format("{} Dist/Count", id)),
        m_count(std::format("{} Count", id)),
        m_direction(std::format("{} Direction", id)),
        m_distance(std::format("{} Distance", id)),
        m_rate(std::format("{} Rate", id)),
        m_index{index},
        m_channelA{channelA},
        m_channelB{channelB},
        m_distancePerPulseCallback{
            HALSIM_RegisterQuadratureEncoderDistancePerPulseCallback(
                index, DistancePerPulseCallbackFunc, this, true)},
        m_countCallback{HALSIM_RegisterQuadratureEncoderCountCallback(
            index, CountCallbackFunc, this, true)},
        m_rateCallback{HALSIM_RegisterQuadratureEncoderRateCallback(
            index, RateCallbackFunc, this, true)},
        m_directionCallback{HALSIM_RegisterQuadratureEncoderDirectionCallback(
            index, DirectionCallbackFunc, this, true)} {}

  QuadratureEncoderSimModel(int32_t index, int channelA, int channelB)
      : QuadratureEncoderSimModel(
            std::format("QuadratureEncoder[{},{}]", channelA, channelB), index,
            channelA, channelB) {}

  explicit QuadratureEncoderSimModel(int32_t index)
      : QuadratureEncoderSimModel(
            index, HALSIM_GetQuadratureEncoderDigitalChannelA(index),
            HALSIM_GetQuadratureEncoderDigitalChannelB(index)) {}

  ~QuadratureEncoderSimModel() override {
    if (m_distancePerPulseCallback != 0) {
      HALSIM_CancelQuadratureEncoderDistancePerPulseCallback(
          m_index, m_distancePerPulseCallback);
    }
    if (m_countCallback != 0) {
      HALSIM_CancelQuadratureEncoderCountCallback(m_index, m_countCallback);
    }
    if (m_rateCallback != 0) {
      HALSIM_CancelQuadratureEncoderRateCallback(m_index, m_rateCallback);
    }
    if (m_directionCallback != 0) {
      HALSIM_CancelQuadratureEncoderDirectionCallback(m_index,
                                                      m_directionCallback);
    }
  }

  void Update() override {}

  bool Exists() override {
    return HALSIM_GetQuadratureEncoderInitialized(m_index);
  }

  int32_t GetIndex() const { return m_index; }

  const char* GetSimDevice() const override {
    if (auto simDevice = HALSIM_GetQuadratureEncoderSimDevice(m_index)) {
      return HALSIM_GetSimDeviceName(simDevice);
    } else {
      return nullptr;
    }
  }

  int GetChannelA() const override { return m_channelA; }
  int GetChannelB() const override { return m_channelB; }

  wpi::glass::DoubleSource* GetDistancePerPulseData() override {
    return &m_distancePerPulse;
  }
  wpi::glass::IntegerSource* GetCountData() override { return &m_count; }
  wpi::glass::BooleanSource* GetDirectionData() override {
    return &m_direction;
  }
  wpi::glass::DoubleSource* GetDistanceData() override { return &m_distance; }
  wpi::glass::DoubleSource* GetRateData() override { return &m_rate; }

  bool GetReverseDirection() override {
    return HALSIM_GetQuadratureEncoderReverseDirection(m_index);
  }

  void SetDistancePerPulse(double val) override {
    HALSIM_SetQuadratureEncoderDistancePerPulse(m_index, val);
  }
  void SetCount(int val) override {
    HALSIM_SetQuadratureEncoderCount(m_index, val);
  }
  void SetDirection(bool val) override {
    HALSIM_SetQuadratureEncoderDirection(m_index, val);
  }
  void SetDistance(double val) override {
    HALSIM_SetQuadratureEncoderDistance(m_index, val);
  }
  void SetRate(double val) override {
    HALSIM_SetQuadratureEncoderRate(m_index, val);
  }

  void SetReverseDirection(bool val) override {
    HALSIM_SetQuadratureEncoderReverseDirection(m_index, val);
  }

 private:
  static void DistancePerPulseCallbackFunc(const char*, void* param,
                                           const HAL_Value* value) {
    if (value->type == HAL_DOUBLE) {
      auto self = static_cast<QuadratureEncoderSimModel*>(param);
      double distPerPulse = value->data.v_double;
      self->m_distancePerPulse.SetValue(distPerPulse);
      self->m_distance.SetValue(self->m_count.GetValue() * distPerPulse);
    }
  }

  static void CountCallbackFunc(const char*, void* param,
                                const HAL_Value* value) {
    if (value->type == HAL_INT) {
      auto self = static_cast<QuadratureEncoderSimModel*>(param);
      double count = value->data.v_int;
      self->m_count.SetValue(count);
      self->m_distance.SetValue(count * self->m_distancePerPulse.GetValue());
    }
  }

  static void DirectionCallbackFunc(const char*, void* param,
                                    const HAL_Value* value) {
    if (value->type == HAL_BOOLEAN) {
      static_cast<QuadratureEncoderSimModel*>(param)->m_direction.SetValue(
          value->data.v_boolean);
    }
  }

  static void RateCallbackFunc(const char*, void* param,
                               const HAL_Value* value) {
    if (value->type == HAL_DOUBLE) {
      static_cast<QuadratureEncoderSimModel*>(param)->m_rate.SetValue(
          value->data.v_double);
    }
  }

  wpi::glass::DoubleSource m_distancePerPulse;
  wpi::glass::IntegerSource m_count;
  wpi::glass::BooleanSource m_direction;
  wpi::glass::DoubleSource m_distance;
  wpi::glass::DoubleSource m_rate;

  int32_t m_index;
  int m_channelA;
  int m_channelB;
  int32_t m_distancePerPulseCallback;
  int32_t m_countCallback;
  int32_t m_rateCallback;
  int32_t m_directionCallback;
};

class QuadratureEncodersSimModel : public wpi::glass::QuadratureEncodersModel {
 public:
  QuadratureEncodersSimModel() : m_models(HAL_GetNumQuadratureEncoders()) {}

  void Update() override;

  bool Exists() override { return true; }

  void ForEachQuadratureEncoder(
      wpi::util::function_ref<void(wpi::glass::QuadratureEncoderModel& model,
                                   int index)>
          func) override;

 private:
  std::vector<std::unique_ptr<QuadratureEncoderSimModel>> m_models;
};
}  // namespace

void QuadratureEncodersSimModel::Update() {
  for (int32_t i = 0, iend = static_cast<int32_t>(m_models.size()); i < iend;
       ++i) {
    auto& model = m_models[i];
    if (HALSIM_GetQuadratureEncoderInitialized(i)) {
      if (!model) {
        model = std::make_unique<QuadratureEncoderSimModel>(i);
      }
    } else {
      model.reset();
    }
  }
}

void QuadratureEncodersSimModel::ForEachQuadratureEncoder(
    wpi::util::function_ref<void(wpi::glass::QuadratureEncoderModel& model,
                                 int index)>
        func) {
  for (int32_t i = 0, iend = static_cast<int32_t>(m_models.size()); i < iend;
       ++i) {
    if (auto model = m_models[i].get()) {
      func(*model, i);
    }
  }
}

static bool QuadratureEncodersAnyInitialized() {
  static const int32_t num = HAL_GetNumQuadratureEncoders();
  for (int32_t i = 0; i < num; ++i) {
    if (HALSIM_GetQuadratureEncoderInitialized(i)) {
      return true;
    }
  }
  return false;
}

void QuadratureEncoderSimGui::Initialize() {
  HALSimGui::halProvider->Register(
      "Quadrature Encoders", QuadratureEncodersAnyInitialized,
      [] { return std::make_unique<QuadratureEncodersSimModel>(); },
      [](wpi::glass::Window* win, wpi::glass::Model* model) {
        win->SetFlags(ImGuiWindowFlags_AlwaysAutoResize);
        win->SetDefaultPos(5, 250);
        return wpi::glass::MakeFunctionView([=] {
          DisplayQuadratureEncoders(
              static_cast<QuadratureEncodersSimModel*>(model));
        });
      });
}

wpi::glass::QuadratureEncodersModel&
QuadratureEncoderSimGui::GetQuadratureEncodersModel() {
  static auto model = HALSimGui::halProvider->GetModel("Quadrature Encoders");
  assert(model);
  return *static_cast<wpi::glass::QuadratureEncodersModel*>(model);
}
