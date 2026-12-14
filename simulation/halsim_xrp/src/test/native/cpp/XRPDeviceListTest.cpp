// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/xrp/XRPDeviceList.hpp"

#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace wpilibxrp;
using wpi::net::BluetoothAddressType;
using wpi::net::BluetoothLEDeviceInfo;

TEST_CASE("Selecting a different XRP disconnects the active device",
          "[xrp][selection]") {
  XRPConnectionStatus status;
  status.connected = true;
  status.targetAddress = "11:22:33:44:55:66";
  status.addressType = BluetoothAddressType::PUBLIC;
  status.targetName = "Blue";
  BluetoothLEDeviceInfo device{status.targetAddress, "WPIXRP-Blue",
                               status.addressType};

  CHECK_FALSE(ShouldDisconnectOnXRPSelection(status, device));

  SECTION("A different address type identifies a different device") {
    device.addressType = BluetoothAddressType::RANDOM;
    CHECK(ShouldDisconnectOnXRPSelection(status, device));
  }

  SECTION("Two XRPs can have the same name") {
    device.target = "AA:BB:CC:DD:EE:FF";
    CHECK(ShouldDisconnectOnXRPSelection(status, device));

    status.connected = false;
    status.connecting = true;
    CHECK(ShouldDisconnectOnXRPSelection(status, device));

    status.connecting = false;
    CHECK_FALSE(ShouldDisconnectOnXRPSelection(status, device));
  }
}

TEST_CASE("XRP device selection after a Bluetooth scan", "[xrp][scan]") {
  XRPConnectionStatus status;
  status.connected = true;
  status.targetAddress = "11:22:33:44:55:66";
  status.addressType = BluetoothAddressType::PUBLIC;
  status.targetName = "Blue";
  std::vector<BluetoothLEDeviceInfo> devices;
  auto select = [&] {
    return GetXRPScanSelection(devices, status, status.targetAddress,
                               status.addressType, 0);
  };

  SECTION("An empty scan keeps the connected XRP selected") {
    REQUIRE(select() == 0);
    REQUIRE(devices.size() == 1);
    CHECK(devices[0].target == status.targetAddress);
    CHECK(devices[0].addressType == status.addressType);
    CHECK(devices[0].name == status.targetName);
  }

  SECTION("A different XRP cannot take the connected device's place") {
    devices.push_back({"AA:BB:CC:DD:EE:FF", "WPIXRP-Red"});
    int index = select();
    REQUIRE(devices.size() == 2);
    REQUIRE(index >= 0);
    CHECK(devices.at(index).target == status.targetAddress);
  }

  SECTION("A rediscovered XRP keeps its advertised name without duplication") {
    devices.push_back(
        {status.targetAddress, "WPIXRP-Blue", status.addressType});
    REQUIRE(select() == 0);
    REQUIRE(devices.size() == 1);
    CHECK(devices[0].name == "WPIXRP-Blue");
  }

  SECTION("The same address with a different address type is distinct") {
    devices.push_back(
        {status.targetAddress, "WPIXRP-Red", BluetoothAddressType::RANDOM});
    int index = select();
    REQUIRE(devices.size() == 2);
    REQUIRE(index >= 0);
    CHECK(devices.at(index).addressType == status.addressType);
  }

  SECTION("An in-progress connection also survives a scan") {
    status.connected = false;
    status.connecting = true;
    REQUIRE(select() == 0);
    REQUIRE(devices.size() == 1);
    CHECK(devices[0].target == status.targetAddress);
  }

  SECTION("A disconnected target is not retained after an empty scan") {
    status.connected = false;
    CHECK(select() == -1);
    CHECK(devices.empty());
  }
}
