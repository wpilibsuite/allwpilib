// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/QuadratureEncoderSim.hpp"

#include <memory>
#include <stdexcept>

#include "wpi/hal/simulation/QuadratureEncoderData.h"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"

using namespace wpi;
using namespace wpi::sim;

QuadratureEncoderSim::QuadratureEncoderSim(const QuadratureEncoder& encoder)
    : m_index{encoder.GetFPGAIndex()} {}

QuadratureEncoderSim QuadratureEncoderSim::CreateForChannel(int channel) {
  int index = HALSIM_FindQuadratureEncoderForChannel(channel);
  if (index < 0) {
    throw std::out_of_range("no encoder found for channel");
  }
  return QuadratureEncoderSim{index};
}

QuadratureEncoderSim QuadratureEncoderSim::CreateForIndex(int index) {
  return QuadratureEncoderSim{index};
}

std::unique_ptr<CallbackStore>
QuadratureEncoderSim::RegisterInitializedCallback(NotifyCallback callback,
                                                  bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback,
      &HALSIM_CancelQuadratureEncoderInitializedCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderInitializedCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

bool QuadratureEncoderSim::GetInitialized() const {
  return HALSIM_GetQuadratureEncoderInitialized(m_index);
}

void QuadratureEncoderSim::SetInitialized(bool initialized) {
  HALSIM_SetQuadratureEncoderInitialized(m_index, initialized);
}

std::unique_ptr<CallbackStore> QuadratureEncoderSim::RegisterCountCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback, &HALSIM_CancelQuadratureEncoderCountCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderCountCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

int QuadratureEncoderSim::GetCount() const {
  return HALSIM_GetQuadratureEncoderCount(m_index);
}

void QuadratureEncoderSim::SetCount(int count) {
  HALSIM_SetQuadratureEncoderCount(m_index, count);
}

std::unique_ptr<CallbackStore> QuadratureEncoderSim::RegisterRateCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback, &HALSIM_CancelQuadratureEncoderRateCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderRateCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

std::unique_ptr<CallbackStore> QuadratureEncoderSim::RegisterResetCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback, &HALSIM_CancelQuadratureEncoderResetCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderResetCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

bool QuadratureEncoderSim::GetReset() const {
  return HALSIM_GetQuadratureEncoderReset(m_index);
}

void QuadratureEncoderSim::SetReset(bool reset) {
  HALSIM_SetQuadratureEncoderReset(m_index, reset);
}

std::unique_ptr<CallbackStore> QuadratureEncoderSim::RegisterDirectionCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback, &HALSIM_CancelQuadratureEncoderDirectionCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderDirectionCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

bool QuadratureEncoderSim::GetDirection() const {
  return HALSIM_GetQuadratureEncoderDirection(m_index);
}

void QuadratureEncoderSim::SetDirection(bool direction) {
  HALSIM_SetQuadratureEncoderDirection(m_index, direction);
}

std::unique_ptr<CallbackStore>
QuadratureEncoderSim::RegisterReverseDirectionCallback(NotifyCallback callback,
                                                       bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback,
      &HALSIM_CancelQuadratureEncoderReverseDirectionCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderReverseDirectionCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

bool QuadratureEncoderSim::GetReverseDirection() const {
  return HALSIM_GetQuadratureEncoderReverseDirection(m_index);
}

void QuadratureEncoderSim::SetReverseDirection(bool reverseDirection) {
  HALSIM_SetQuadratureEncoderReverseDirection(m_index, reverseDirection);
}

std::unique_ptr<CallbackStore>
QuadratureEncoderSim::RegisterDistancePerPulseCallback(NotifyCallback callback,
                                                       bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      m_index, -1, callback,
      &HALSIM_CancelQuadratureEncoderDistancePerPulseCallback);
  store->SetUid(HALSIM_RegisterQuadratureEncoderDistancePerPulseCallback(
      m_index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

double QuadratureEncoderSim::GetDistancePerPulse() const {
  return HALSIM_GetQuadratureEncoderDistancePerPulse(m_index);
}

void QuadratureEncoderSim::SetDistancePerPulse(double distancePerPulse) {
  HALSIM_SetQuadratureEncoderDistancePerPulse(m_index, distancePerPulse);
}

void QuadratureEncoderSim::ResetData() {
  HALSIM_ResetQuadratureEncoderData(m_index);
}

void QuadratureEncoderSim::SetDistance(double distance) {
  HALSIM_SetQuadratureEncoderDistance(m_index, distance);
}

double QuadratureEncoderSim::GetDistance() const {
  return HALSIM_GetQuadratureEncoderDistance(m_index);
}

void QuadratureEncoderSim::SetRate(double rate) {
  HALSIM_SetQuadratureEncoderRate(m_index, rate);
}

double QuadratureEncoderSim::GetRate() const {
  return HALSIM_GetQuadratureEncoderRate(m_index);
}
