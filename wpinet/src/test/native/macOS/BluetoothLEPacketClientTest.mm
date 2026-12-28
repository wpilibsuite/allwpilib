// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/BluetoothLEPacketClient.hpp"

#include <chrono>
#include <memory>

#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>
#include <catch2/catch_test_macros.hpp>
#import <objc/runtime.h>

#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"
#include "wpi/util/scope"

using namespace wpi::net;

@interface WPINetTestPeripheral : NSObject
@property(nonatomic, strong) NSUUID* identifier;
@property(nonatomic) BOOL writable;
@property(nonatomic, strong) NSMutableArray<NSData*>* writes;
@end

@implementation WPINetTestPeripheral
- (BOOL)canSendWriteWithoutResponse {
  return _writable;
}
- (void)writeValue:(NSData*)value
    forCharacteristic:(CBCharacteristic*)characteristic
                 type:(CBCharacteristicWriteType)type {
  [_writes addObject:value];
}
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
  [(id)_delegate setValue:notification forKey:@"statusCharacteristic"];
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

  SECTION("A blocked ordered control cannot be overtaken") {
    central.peripheral.writes = [[NSMutableArray alloc] init];
    auto subscribe = [&] {
      dispatch_sync(central.queue, ^{
        [central finishSubscription];
        [(id)central.delegate setValue:[[NSObject alloc] init]
                                forKey:@"controlCharacteristic"];
      });
    };
    auto resume = [&] {
      dispatch_sync(central.queue, ^{
        central.peripheral.writable = YES;
        [(id<CBPeripheralDelegate>)central.delegate
            peripheralIsReadyToSendWriteWithoutResponse:(id)central.peripheral];
      });
      [central drain];
    };
    subscribe();
    const uint8_t disabled[] = {0};
    const uint8_t enabled[] = {1};
    SECTION("Only one disabled cycle is needed") {
      REQUIRE(client->Send(disabled, BluetoothPacketSendMode::QUEUED));
      [central drain];
      CHECK_FALSE(client->Send(enabled));
      CHECK_FALSE(client->Send(enabled, BluetoothPacketSendMode::QUEUED));
      CHECK(central.peripheral.writes.count == 0);
      resume();
      REQUIRE(client->Send(enabled));
      [central drain];
      REQUIRE(central.peripheral.writes.count == 2);
      CHECK([central.peripheral.writes[0]
          isEqualToData:[NSData dataWithBytes:disabled length:1]]);
      CHECK([central.peripheral.writes[1]
          isEqualToData:[NSData dataWithBytes:enabled length:1]]);
    }
    SECTION("Expired command releases the slot without writing") {
      using Clock = std::chrono::steady_clock;
      auto deadline = Clock::now() + std::chrono::hours{1};
      REQUIRE(client->SendQueuedUntil(disabled, deadline));
      [central drain];

      // Expire the stored deadline on the delegate queue before signalling
      // writability. The command must have made it into the pending slot.
      Ivar pending = class_getInstanceVariable(object_getClass(central.delegate),
                                              "_pendingDeadline");
      REQUIRE(pending != nullptr);
      __block bool queued = false;
      dispatch_sync(central.queue, ^{
        auto base = static_cast<char*>((__bridge void*)central.delegate);
        auto& stored = *reinterpret_cast<Clock::time_point*>(
            base + ivar_getOffset(pending));
        queued = stored == deadline;
        stored = Clock::time_point::min();
      });
      REQUIRE(queued);
      resume();
      CHECK(central.peripheral.writes.count == 0);
      CHECK(client->Send(disabled));
      [central drain];
    }
    SECTION("A pending write cannot cross a reconnect") {
      REQUIRE(client->Send(disabled, BluetoothPacketSendMode::QUEUED));
      [central drain];
      client->Disconnect();
      [central drain];
      REQUIRE(client->Connect(config));
      [central drain];
      dispatch_sync(central.queue, ^{
        [central.delegate centralManager:(id)central
                 didDisconnectPeripheral:(id)central.peripheral
                                   error:nil];
      });
      subscribe();
      resume();
      REQUIRE(client->GetStatus().connected);
      CHECK(central.peripheral.writes.count == 0);
    }
  }

  SECTION("Bound best-effort sends on the delegate queue") {
    __block bool first = false;
    __block bool second = false;
    dispatch_sync(central.queue, ^{
      [central finishSubscription];
      [(id)central.delegate setValue:[[NSObject alloc] init]
                              forKey:@"controlCharacteristic"];
      const uint8_t packet[] = {1};
      first = client->Send(packet);
      second = client->Send(packet);
    });
    [central drain];
    CHECK(first);
    CHECK_FALSE(second);
    CHECK(client->GetStatus().packetsSent == 0);
    const uint8_t packet[] = {1};
    CHECK(client->Send(packet));
    [central drain];
  }

  SECTION("Reject an old notification object with the same UUID") {
    dispatch_sync(central.queue, ^{
      WPINetTestNotification* stale = [[WPINetTestNotification alloc] init];
      stale.UUID =
          [CBUUID UUIDWithString:@"00000000-0000-0000-0000-000000000003"];
      [(id<CBPeripheralDelegate>)central.delegate
                                           peripheral:(id)central.peripheral
          didUpdateNotificationStateForCharacteristic:(id)stale
                                                error:nil];
    });
    CHECK_FALSE(client->GetStatus().connected);
  }

  SECTION("Invalidate only the selected service") {
    dispatch_sync(central.queue, ^{
      [central finishSubscription];
      id selected = [[NSObject alloc] init];
      [(id)central.delegate setValue:selected forKey:@"service"];
      [(id<CBPeripheralDelegate>)central.delegate
                 peripheral:(id)central.peripheral
          didModifyServices:@[ selected ]];
    });
    CHECK_FALSE(client->GetStatus().connected);
    CHECK_FALSE(client->GetStatus().error.empty());
  }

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
