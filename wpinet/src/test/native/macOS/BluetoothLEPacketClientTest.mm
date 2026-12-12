// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "wpi/net/BluetoothLEPacketClient.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/scope"

using namespace wpi::net;

@interface WPINetTestPeripheral : NSObject
@property(nonatomic, strong) NSUUID* identifier;
@end

@implementation WPINetTestPeripheral
- (NSUInteger)maximumWriteValueLengthForType:(CBCharacteristicWriteType)type {
  return 20;
}
@end

@interface WPINetTestNotification : NSObject
@property(nonatomic, strong) CBUUID* UUID;
@end

@implementation WPINetTestNotification
- (BOOL)isNotifying {
  return YES;
}
@end

// Cancellation and notification completion are driven explicitly by the test
// on the same serial queue used for the real CoreBluetooth delegate.
@interface WPINetTestCentral : NSObject
@property(nonatomic, weak) id<CBCentralManagerDelegate> delegate;
@property(nonatomic, strong) dispatch_queue_t queue;
@property(nonatomic, strong) WPINetTestPeripheral* peripheral;
@property(nonatomic) int connects;
@property(nonatomic) int cancels;
@end

@implementation WPINetTestCentral
- (CBManagerState)state {
  return CBManagerStatePoweredOn;
}
- (NSArray*)retrievePeripheralsWithIdentifiers:(NSArray*)identifiers {
  return @[ _peripheral ];
}
- (void)stopScan {
}
- (void)connectPeripheral:(CBPeripheral*)peripheral options:(NSDictionary*)options {
  ++_connects;
}
- (void)cancelPeripheralConnection:(CBPeripheral*)peripheral {
  ++_cancels;
}
- (void)drain {
  dispatch_sync(_queue, ^{});
}
- (void)finishSubscription {
  WPINetTestNotification* notification = [[WPINetTestNotification alloc] init];
  notification.UUID = [CBUUID UUIDWithString:@"00000000-0000-0000-0000-000000000003"];
  [(id<CBPeripheralDelegate>)_delegate peripheral:(id)_peripheral
      didUpdateNotificationStateForCharacteristic:(id)notification
                                            error:nil];
}
@end

TEST_CASE("CoreBluetooth replacement and inline error teardown", "[bluetooth]") {
  WPINetTestCentral* central = [[WPINetTestCentral alloc] init];
  central.peripheral = [[WPINetTestPeripheral alloc] init];
  central.peripheral.identifier = [NSUUID UUID];

  // Replace only wpinet's manager factory for the lifetime of this test.
  Method factory = class_getInstanceMethod(objc_getClass("WPINetMacBluetoothLEPacketClient"),
                                           sel_registerName("centralManagerForQueue:"));
  REQUIRE(factory != nullptr);
  IMP stub = imp_implementationWithBlock(^(id delegate, dispatch_queue_t queue) {
    central.delegate = delegate;
    central.queue = queue;
    return (CBCentralManager*)(id)central;
  });
  IMP original = method_setImplementation(factory, stub);
  wpi::util::scope_exit restore{[&] {
    method_setImplementation(factory, original);
    imp_removeBlock(stub);
  }};

  auto loop = uv::Loop::Create();
  std::shared_ptr<BluetoothLEPacketClient> client;
  bool released = false;
  int cancelsAtError = 0;
  client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {},
      [&](const auto& status) {
        if (status.error == "Packet is larger than Bluetooth transport MTU") {
          [central drain];
          cancelsAtError = central.cancels;
          client.reset();
          released = true;
        }
      });
  REQUIRE(client);
  BluetoothLEPacketClientConfig config;
  config.address = central.peripheral.identifier.UUIDString.UTF8String;
  config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
  config.gattControlCharacteristicUuid = "00000000-0000-0000-0000-000000000002";
  config.gattStatusCharacteristicUuid = "00000000-0000-0000-0000-000000000003";
  config.maxPacketSize = 1;
  REQUIRE(client->Connect(config));
  [central drain];
  REQUIRE(central.connects == 1);

  SECTION("Destroy the client in the inline send error callback") {
    dispatch_sync(central.queue, ^{
      [central finishSubscription];
    });
    REQUIRE(client->GetStatus().connected);
    // Drain queued status callbacks before entering Send from the loop.
    loop->Run(uv::Loop::Mode::NO_WAIT);
    auto timer = uv::Timer::Create(loop);
    timer->timeout.connect([&] {
      const uint8_t packet[] = {1, 2};
      CHECK_FALSE(client->Send(packet));
      CHECK(released);
      timer->Close();
    });
    timer->Start(uv::Timer::Time{0});
    loop->Run(uv::Loop::Mode::NO_WAIT);
    CHECK(cancelsAtError == 1);
  }

  SECTION("Wait for the old terminal event before reusing the peripheral") {
    bool pending = false;
    SECTION("Replace a connected peripheral") {
      dispatch_sync(central.queue, ^{
        [central finishSubscription];
      });
    }
    SECTION("Disconnect explicitly before reconnecting") {
      dispatch_sync(central.queue, ^{
        [central finishSubscription];
      });
      client->Disconnect();
      [central drain];
    }
    SECTION("Replace a pending connection") { pending = true; }
    REQUIRE(client->Connect(config));
    [central drain];
    CHECK(central.cancels == 1);
    CHECK(central.connects == 1);
    dispatch_sync(central.queue, ^{
      if (pending) {
        [central.delegate centralManager:(id)central
              didFailToConnectPeripheral:(id)central.peripheral
                                   error:nil];
      } else {
        [central.delegate centralManager:(id)central
                 didDisconnectPeripheral:(id)central.peripheral
                                   error:nil];
      }
    });
    CHECK(central.connects == 2);
    CHECK(client->GetStatus().connecting);
    dispatch_sync(central.queue, ^{
      [central finishSubscription];
    });
    CHECK(client->GetStatus().connected);
  }
  client.reset();
  loop->Run();
}
