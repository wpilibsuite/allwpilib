// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/xrp/XRPDeviceList.hpp"

#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace wpilibxrp;
using wpi::net::BluetoothAddressType;
using wpi::net::BluetoothLEDeviceInfo;

TEST_CASE("XRP scan distinguishes available, anonymous and labeled devices",
          "[xrp][scan]") {
  BluetoothLEDeviceInfo device{"11:22:33:44:55:66", "WPIXRP-Blue"};
  CHECK(PrepareXRPDevice(device));
  CHECK(XRPUsageText(device, {}).empty());
  auto& data = device.serviceData[XRP_GATT_SERVICE_UUID];
  data = {1, 0x63, 0x1a, 0x49, 0x26};
  CHECK(XRPUsageText(device, {}) == "In use");
  data.insert(data.end(), {'T', 'a', 'b', 'l', 'e', ' ', '0', '7'});
  CHECK(PrepareXRPDevice(device));
  CHECK(device.name == "WPIXRP-Blue");
  CHECK(XRPUsageText(device, {}) == "In use by Table 07");
  device.name.clear();
  CHECK(PrepareXRPDevice(device));
  CHECK(device.name == "WPIXRP-631a-4926");
  CHECK(XRPUsageText(device, {}) == "In use by Table 07");
}

TEST_CASE("Unrelated or invalid service data cannot mark an XRP busy",
          "[xrp][scan]") {
  BluetoothLEDeviceInfo device{"11:22:33:44:55:66", "Other"};
  device.serviceData["7d2ea28b-f7bd-485d-9d6a-2c3f0b214a3f"] = {1, 1, 2, 3, 4};
  CHECK_FALSE(PrepareXRPDevice(device));
  auto& data = device.serviceData[XRP_GATT_SERVICE_UUID];
  SECTION("Truncated ID") {
    data = {1, 1, 2, 3};
  }
  SECTION("Unknown version") {
    data = {2, 1, 2, 3, 4};
  }
  SECTION("Long label") {
    data = {1, 1, 2, 3, 4, '1', '2', '3', '4', '5', '6', '7', '8', '9'};
  }
  SECTION("Embedded null") {
    data = {1, 1, 2, 3, 4, 'A', 0, 'B'};
  }
  SECTION("Non-ASCII label") {
    data = {1, 1, 2, 3, 4, 0xff};
  }
  CHECK_FALSE(PrepareXRPDevice(device));
  CHECK_FALSE(GetXRPBusyLabel(device));
  device.name = "WPIXRP-Blue";
  CHECK(PrepareXRPDevice(device));
  CHECK(XRPUsageText(device, {}).empty());
}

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

  SECTION("Our own broadcast cannot leave the device busy after disconnect") {
    devices.push_back(
        {status.targetAddress, "WPIXRP-Blue", status.addressType});
    devices[0].serviceData[XRP_GATT_SERVICE_UUID] = {1, 1, 2, 3, 4, 'A'};
    CHECK(XRPUsageText(devices[0], status) == "Connected here");
    REQUIRE(select() == 0);
    CHECK(XRPUsageText(devices[0], status) == "Connected here");
    status.connected = false;
    CHECK(XRPUsageText(devices[0], status).empty());
  }

  SECTION("Prefer an available XRP when the previous target is missing") {
    status.connected = false;
    devices.push_back({"AA:BB:CC:DD:EE:FF", "WPIXRP-Red"});
    devices[0].serviceData[XRP_GATT_SERVICE_UUID] = {1, 1, 2, 3, 4};
    devices.push_back({"AA:BB:CC:DD:EE:00", "WPIXRP-Green"});
    CHECK(select() == 1);
    status.targetAddress = devices[0].target;
    status.addressType = devices[0].addressType;
    CHECK(select() == 0);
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
