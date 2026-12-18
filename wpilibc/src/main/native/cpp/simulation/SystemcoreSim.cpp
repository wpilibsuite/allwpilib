// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/SystemcoreSim.hpp"

#include <memory>
#include <string>

#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/util/string.hpp"

using namespace wpi;
using namespace wpi::sim;

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterVInVoltageCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreVInVoltageCallback);
  store->SetUid(HALSIM_RegisterSystemcoreVInVoltageCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

wpi::units::volt_t SystemcoreSim::GetVInVoltage() {
  return wpi::units::volt_t{HALSIM_GetSystemcoreVInVoltage()};
}

void SystemcoreSim::SetVInVoltage(wpi::units::volt_t vInVoltage) {
  HALSIM_SetSystemcoreVInVoltage(vInVoltage.value());
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterUserCurrent3V3Callback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreUserCurrent3V3Callback);
  store->SetUid(HALSIM_RegisterSystemcoreUserCurrent3V3Callback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

wpi::units::ampere_t SystemcoreSim::GetUserCurrent3V3() {
  return wpi::units::ampere_t{HALSIM_GetSystemcoreUserCurrent3V3()};
}

void SystemcoreSim::SetUserCurrent3V3(wpi::units::ampere_t userCurrent3V3) {
  HALSIM_SetSystemcoreUserCurrent3V3(userCurrent3V3.value());
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterUserActive3V3Callback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreUserActive3V3Callback);
  store->SetUid(HALSIM_RegisterSystemcoreUserActive3V3Callback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

bool SystemcoreSim::GetUserActive3V3() {
  return HALSIM_GetSystemcoreUserActive3V3();
}

void SystemcoreSim::SetUserActive3V3(bool userActive3V3) {
  HALSIM_SetSystemcoreUserActive3V3(userActive3V3);
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterUserFaults3V3Callback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreUserFaults3V3Callback);
  store->SetUid(HALSIM_RegisterSystemcoreUserFaults3V3Callback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

int SystemcoreSim::GetUserFaults3V3() {
  return HALSIM_GetSystemcoreUserFaults3V3();
}

void SystemcoreSim::SetUserFaults3V3(int userFaults3V3) {
  HALSIM_SetSystemcoreUserFaults3V3(userFaults3V3);
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterBrownoutVoltageCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreBrownoutVoltageCallback);
  store->SetUid(HALSIM_RegisterSystemcoreBrownoutVoltageCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

wpi::units::volt_t SystemcoreSim::GetBrownoutVoltage() {
  return wpi::units::volt_t{HALSIM_GetSystemcoreBrownoutVoltage()};
}

void SystemcoreSim::SetBrownoutVoltage(wpi::units::volt_t vInVoltage) {
  HALSIM_SetSystemcoreBrownoutVoltage(vInVoltage.value());
}

std::unique_ptr<CallbackStore>
SystemcoreSim::RegisterBrownoutRecoveryVoltageCallback(NotifyCallback callback,
                                                       bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreBrownoutRecoveryVoltageCallback);
  store->SetUid(HALSIM_RegisterSystemcoreBrownoutRecoveryVoltageCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

wpi::units::volt_t SystemcoreSim::GetBrownoutRecoveryVoltage() {
  return wpi::units::volt_t{HALSIM_GetSystemcoreBrownoutRecoveryVoltage()};
}

void SystemcoreSim::SetBrownoutRecoveryVoltage(
    wpi::units::volt_t brownoutRecoveryVoltage) {
  HALSIM_SetSystemcoreBrownoutRecoveryVoltage(brownoutRecoveryVoltage.value());
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterCANBusModeCallback(
    CANPort busId, NotifyCallback callback, bool initialNotify) {
  int index = static_cast<int>(busId);
  auto store = std::make_unique<CallbackStore>(
      index, -1, callback, &HALSIM_CancelSystemcoreCANBusModeCallback);
  store->SetUid(HALSIM_RegisterSystemcoreCANBusModeCallback(
      index, &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

CANBusMode SystemcoreSim::GetCANBusMode(CANPort busId) {
  return static_cast<CANBusMode>(
      HALSIM_GetSystemcoreCANBusMode(static_cast<int>(busId)));
}

void SystemcoreSim::SetCANBusMode(CANPort busId, CANBusMode mode) {
  HALSIM_SetSystemcoreCANBusMode(static_cast<int>(busId),
                                 static_cast<HAL_CANBusMode>(mode));
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterCPUTempCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreCPUTempCallback);
  store->SetUid(HALSIM_RegisterSystemcoreCPUTempCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

wpi::units::celsius_t SystemcoreSim::GetCPUTemp() {
  return wpi::units::celsius_t{HALSIM_GetSystemcoreCPUTemp()};
}

void SystemcoreSim::SetCPUTemp(wpi::units::celsius_t cpuTemp) {
  HALSIM_SetSystemcoreCPUTemp(cpuTemp.value());
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterCPUUtilizationCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreCPUUtilizationCallback);
  store->SetUid(HALSIM_RegisterSystemcoreCPUUtilizationCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

double SystemcoreSim::GetCPUUtilization() {
  return HALSIM_GetSystemcoreCPUUtilization();
}

void SystemcoreSim::SetCPUUtilization(double cpuUtilization) {
  HALSIM_SetSystemcoreCPUUtilization(cpuUtilization);
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterRAMAvailableCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreRAMAvailableCallback);
  store->SetUid(HALSIM_RegisterSystemcoreRAMAvailableCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

int64_t SystemcoreSim::GetRAMAvailable() {
  return HALSIM_GetSystemcoreRAMAvailable();
}

void SystemcoreSim::SetRAMAvailable(int64_t ramAvailable) {
  HALSIM_SetSystemcoreRAMAvailable(ramAvailable);
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterStorageAvailableCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreStorageAvailableCallback);
  store->SetUid(HALSIM_RegisterSystemcoreStorageAvailableCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

int64_t SystemcoreSim::GetStorageAvailable() {
  return HALSIM_GetSystemcoreStorageAvailable();
}

void SystemcoreSim::SetStorageAvailable(int64_t storageAvailable) {
  HALSIM_SetSystemcoreStorageAvailable(storageAvailable);
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterBrownoutCountCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreBrownoutCountCallback);
  store->SetUid(HALSIM_RegisterSystemcoreBrownoutCountCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

int32_t SystemcoreSim::GetBrownoutCount() {
  return HALSIM_GetSystemcoreBrownoutCount();
}

void SystemcoreSim::SetBrownoutCount(int32_t brownoutCount) {
  HALSIM_SetSystemcoreBrownoutCount(brownoutCount);
}

std::unique_ptr<CallbackStore> SystemcoreSim::RegisterTeamNumberCallback(
    NotifyCallback callback, bool initialNotify) {
  auto store = std::make_unique<CallbackStore>(
      -1, callback, &HALSIM_CancelSystemcoreTeamNumberCallback);
  store->SetUid(HALSIM_RegisterSystemcoreTeamNumberCallback(
      &CallbackStoreThunk, store.get(), initialNotify));
  return store;
}

int32_t SystemcoreSim::GetTeamNumber() {
  return HALSIM_GetSystemcoreTeamNumber();
}

void SystemcoreSim::SetTeamNumber(int32_t teamNumber) {
  HALSIM_SetSystemcoreTeamNumber(teamNumber);
}

std::string SystemcoreSim::GetSerialNumber() {
  WPI_String serialNum;
  HALSIM_GetSystemcoreSerialNumber(&serialNum);
  std::string serial{wpi::util::to_string_view(&serialNum)};
  WPI_FreeString(&serialNum);
  return serial;
}

void SystemcoreSim::SetSerialNumber(std::string_view serialNumber) {
  auto str = wpi::util::make_string(serialNumber);
  HALSIM_SetSystemcoreSerialNumber(&str);
}

void SystemcoreSim::ResetData() {
  HALSIM_ResetSystemcoreData();
}
