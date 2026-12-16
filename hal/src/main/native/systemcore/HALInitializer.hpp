// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#if __has_include("../HALInitializer.hpp")
#include "../HALInitializer.hpp"
#else
#include "../cpp/HALInitializer.hpp"
#endif

namespace wpi::hal::init {
extern void InitializeCTREPCM();
extern void InitializeA301();
extern void InitializeREVPH();
extern void InitializeAddressableLED();
extern void InitializeAnalogInput();
extern void InitializeAnalogInternal();
extern void InitializeCAN();
extern void InitializeCANAPI();
extern void InitializeCounter();
extern void InitializeDigitalInternal();
extern void InitializeDIO();
extern void InitializeDutyCycle();
extern void InitializeQuadratureEncoder();
extern void InitializeHAL();
extern void InitializeI2C();
extern void InitializeIMU();
extern void InitializeMain();
extern void InitializeNotifier();
extern void InitializeCTREPDP();
extern void InitializeREVPDH();
extern void InitializePorts();
extern void InitializePower();
extern void InitializePWM();
extern void InitializeSerialPort();
extern void InitializeSmartIo();
extern void InitializeThreads();
}  // namespace wpi::hal::init
