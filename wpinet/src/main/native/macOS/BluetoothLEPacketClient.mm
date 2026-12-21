// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/BluetoothLEPacketClient.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#import <CoreBluetooth/CoreBluetooth.h>
#import <Foundation/Foundation.h>

#include "wpi/net/uv/Async.hpp"
#include "wpi/net/uv/Loop.hpp"

namespace uv = wpi::net::uv;

using namespace wpi::net;

@class WPINetMacBluetoothLEPacketClient;

class BluetoothLEPacketClient::Impl
    : public std::enable_shared_from_this<BluetoothLEPacketClient::Impl> {
 public:
  using LoopFunc = std::function<void()>;
  using UvExecFunc = uv::Async<LoopFunc>;

  static std::shared_ptr<Impl> Create(uv::Loop& loop,
                                      PacketCallback packetCallback,
                                      StatusCallback statusCallback);

  Impl(uv::Loop& loop, PacketCallback packetCallback,
       StatusCallback statusCallback);
  ~Impl();

  bool Connect(BluetoothLEPacketClientConfig config);
  void Disconnect(std::string_view reason);
  void Shutdown() {
    m_shuttingDown = true;
    ++m_connectGeneration;
  }
  bool Send(std::span<const uint8_t> packet, BluetoothPacketSendMode mode,
            std::chrono::steady_clock::time_point deadline =
                std::chrono::steady_clock::time_point::max());
  BluetoothLEPacketConnectionStatus GetStatus() const;

  void SetStatus(std::string_view status, uint64_t generation);
  void SetError(std::string_view error, uint64_t generation);
  void SetConnected(BluetoothPacketTransport transport, uint64_t generation);
  void SetDisconnected(std::string_view reason, uint64_t generation);
  void DidReceivePacket(std::span<const uint8_t> packet, uint64_t generation);
  void DidSendPacket(uint64_t generation);
  void FinishQueuedPacket(uint64_t generation);
  bool IsCurrentGeneration(uint64_t generation) const {
    return generation == m_connectGeneration;
  }

 private:
  void SetRequestError(std::string_view error);

  template <typename F>
  bool UpdateStatus(uint64_t generation, F&& func) {
    uint64_t sequence;
    BluetoothLEPacketConnectionStatus snapshot;
    {
      std::scoped_lock lock{m_statusMutex};
      if (generation != m_connectGeneration) {
        return false;
      }
      func(m_status);
      snapshot = m_status;
      sequence = ++m_statusSequence;
    }
    QueueStatus(snapshot, sequence);
    return true;
  }

  void QueueStatus(const BluetoothLEPacketConnectionStatus& snapshot,
                   uint64_t sequence);

  PacketCallback m_packetCallback;
  StatusCallback m_statusCallback;
  std::shared_ptr<UvExecFunc> m_exec;

  __strong WPINetMacBluetoothLEPacketClient* m_client = nil;

  mutable std::mutex m_statusMutex;
  BluetoothLEPacketConnectionStatus m_status;
  uint64_t m_statusSequence = 0;
  uint64_t m_publishedStatusSequence = 0;
  BluetoothLEPacketClientConfig m_config;
  std::atomic<uint64_t> m_connectGeneration{0};
  std::atomic_bool m_shuttingDown{false};
  bool m_queuedPacket = false;
};

namespace {

char MAC_BLUETOOTH_QUEUE_KEY;

// The CoreBluetooth delegate runs on a serial dispatch queue. The bridge
// passes its events to the C++ client, which delivers callbacks on the uv loop.
struct MacBluetoothLEPacketClientBridge {
  void* context = nullptr;
  uint64_t generation = 0;
  bool (*isCurrentGeneration)(void* context, uint64_t generation) = nullptr;
  void (*setStatus)(void* context, std::string_view status,
                    uint64_t generation) = nullptr;
  void (*setError)(void* context, std::string_view error,
                   uint64_t generation) = nullptr;
  void (*setConnected)(void* context, BluetoothPacketTransport transport,
                       uint64_t generation) = nullptr;
  void (*setDisconnected)(void* context, std::string_view reason,
                          uint64_t generation) = nullptr;
  void (*didReceivePacket)(void* context, std::span<const uint8_t> packet,
                            uint64_t generation) = nullptr;
  void (*didSendPacket)(void* context, uint64_t generation) = nullptr;
  void (*finishQueuedPacket)(void* context, uint64_t generation) = nullptr;

  explicit operator bool() const { return context != nullptr; }

  bool IsCurrentGeneration(uint64_t value) const {
    return isCurrentGeneration != nullptr &&
           isCurrentGeneration(context, value);
  }

  void SetStatus(std::string_view status) const {
    if (setStatus != nullptr) {
      setStatus(context, status, generation);
    }
  }

  void SetError(std::string_view error) const {
    if (setError != nullptr) {
      setError(context, error, generation);
    }
  }

  void SetConnected(BluetoothPacketTransport transport) const {
    if (setConnected != nullptr) {
      setConnected(context, transport, generation);
    }
  }

  void SetDisconnected(std::string_view reason) const {
    if (setDisconnected != nullptr) {
      setDisconnected(context, reason, generation);
    }
  }

  void DidReceivePacket(std::span<const uint8_t> packet,
                        uint64_t generation) const {
    if (didReceivePacket != nullptr) {
      didReceivePacket(context, packet, generation);
    }
  }

  void FinishQueuedPacket() const {
    if (finishQueuedPacket != nullptr) {
      finishQueuedPacket(context, generation);
    }
  }

  void DidSendPacket() const {
    if (didSendPacket != nullptr) {
      didSendPacket(context, generation);
    }
  }
};

NSString* ToNSString(std::string_view value) {
  return [[NSString alloc] initWithBytes:value.data()
                                  length:value.size()
                                encoding:NSUTF8StringEncoding];
}

std::string ToString(NSString* value) {
  if (value == nil) {
    return {};
  }
  const char* utf8 = value.UTF8String;
  return utf8 != nullptr ? std::string{utf8} : std::string{};
}

std::string ToString(NSError* error) {
  if (error == nil) {
    return {};
  }
  return ToString(error.localizedDescription);
}

void SortBluetoothDevices(std::vector<BluetoothLEDeviceInfo>* devices) {
  std::stable_sort(devices->begin(), devices->end(),
                   [](const auto& a, const auto& b) {
                     std::string_view aKey =
                         a.name.empty() ? std::string_view{a.target} : a.name;
                     std::string_view bKey =
                         b.name.empty() ? std::string_view{b.target} : b.name;
                     if (aKey != bKey) {
                       return aKey < bKey;
                     }
                     return a.target < b.target;
                   });
}

}  // namespace

@interface WPINetMacBluetoothLEDeviceScanner : NSObject <CBCentralManagerDelegate>
- (BluetoothLEDeviceScanResult)scanForDuration:(NSTimeInterval)duration
                                 stopOnTarget:(NSString*)target;
@end

@implementation WPINetMacBluetoothLEDeviceScanner {
  dispatch_queue_t _queue;
  CBCentralManager* _central;
  dispatch_semaphore_t _done;
  BOOL _finished;
  BOOL _startedScan;
  NSTimeInterval _duration;
  NSString* _stopOnTarget;
  std::vector<BluetoothLEDeviceInfo> _devices;
  std::string _error;
}

- (instancetype)init {
  self = [super init];
  if (self != nil) {
    _queue = dispatch_queue_create("edu.wpi.first.wpinet.bluetooth.scan",
                                   DISPATCH_QUEUE_SERIAL);
  }
  return self;
}

- (BluetoothLEDeviceScanResult)scanForDuration:(NSTimeInterval)duration
                                 stopOnTarget:(NSString*)target {
  _stopOnTarget = [target copy];
  _duration = duration > 0.0 ? duration : 2.0;
  _done = dispatch_semaphore_create(0);
  _finished = NO;
  _startedScan = NO;
  _devices.clear();
  _error.clear();
  _central = [[CBCentralManager alloc] initWithDelegate:self queue:_queue];

  dispatch_time_t deadline = dispatch_time(
      DISPATCH_TIME_NOW, static_cast<int64_t>((_duration + 5.0) * NSEC_PER_SEC));
  dispatch_semaphore_wait(_done, deadline);

  BluetoothLEDeviceScanResult result;
  result.supported = true;
  dispatch_sync(_queue, ^{
    [self finishLocked];
  });
  result.devices = _devices;
  result.error = _error;

  SortBluetoothDevices(&result.devices);
  if (result.error.empty()) {
    result.status =
        std::format("Discovered {} Bluetooth LE devices", result.devices.size());
  }
  return result;
}

- (void)finishLocked {
  if (_finished) {
    return;
  }
  _finished = YES;
  [_central stopScan];
  _central.delegate = nil;
  _central = nil;
  dispatch_semaphore_signal(_done);
}

- (void)centralManagerDidUpdateState:(CBCentralManager*)central {
  if (central.state == CBManagerStatePoweredOn) {
    if (_startedScan) {
      return;
    }
    _startedScan = YES;
    [_central scanForPeripheralsWithServices:nil
                                     options:@{
                                       CBCentralManagerScanOptionAllowDuplicatesKey : @YES
                                     }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,
                                 static_cast<int64_t>(_duration * NSEC_PER_SEC)),
                   _queue, ^{
      [self finishLocked];
    });
    return;
  }

  if (central.state == CBManagerStatePoweredOff) {
    _error = "Bluetooth is powered off";
    [self finishLocked];
  } else if (central.state == CBManagerStateUnsupported) {
    _error = "Bluetooth LE is unsupported on this Mac";
    [self finishLocked];
  } else if (central.state == CBManagerStateUnauthorized) {
    _error = "Bluetooth permission was denied";
    [self finishLocked];
  }
}

- (void)centralManager:(CBCentralManager*)central
    didDiscoverPeripheral:(CBPeripheral*)peripheral
        advertisementData:(NSDictionary<NSString*, id>*)advertisementData
                     RSSI:(NSNumber*)RSSI {
  (void)central;
  (void)RSSI;

  BluetoothLEDeviceInfo device;
  device.target = ToString(peripheral.identifier.UUIDString);
  NSString* advertisedName = advertisementData[CBAdvertisementDataLocalNameKey];
  NSString* name = advertisedName.length > 0 ? advertisedName : peripheral.name;
  device.name = ToString(name);
  device.addressType = BluetoothAddressType::RANDOM;
  device.pairable = false;
  NSDictionary<CBUUID*, NSData*>* services =
      advertisementData[CBAdvertisementDataServiceDataKey];
  for (CBUUID* uuid in services) {
    NSData* value = services[uuid];
    // CoreBluetooth already supplies display-order UUIDs.
    auto key = ToString(uuid.UUIDString.lowercaseString);
    if (key.size() == 4)
      key = "0000" + key;
    if (key.size() == 8)
      key += "-0000-1000-8000-00805f9b34fb";
    if (key.size() != 36)
      continue;
    auto& payload = device.serviceData[key];
    payload.resize(value.length);
    if (value.length) {
      [value getBytes:payload.data() length:value.length];
    }
  }

  // A name-only scan response cannot confirm that a busy owner has left.
  bool primary = !device.serviceData.empty() ||
                 [advertisementData[CBAdvertisementDataIsConnectable] boolValue];
  device.advertisementReceived = primary;
  auto it = std::find_if(_devices.begin(), _devices.end(), [&](const auto& d) {
    return d.target == device.target;
  });
  if (it == _devices.end()) {
    _devices.emplace_back(std::move(device));
  } else {
    if (advertisedName.length || it->name.empty()) {
      it->name = std::move(device.name);
    }
    // A separate scan response may only contain the device name.
    if (primary) {
      it->advertisementReceived = true;
      it->serviceData = std::move(device.serviceData);
    }
  }
  if (_stopOnTarget.length &&
      [_stopOnTarget caseInsensitiveCompare:peripheral.identifier.UUIDString] ==
          NSOrderedSame) {
    [self finishLocked];
  }
}

@end

@interface WPINetMacBluetoothLEPacketClient
    : NSObject <CBCentralManagerDelegate, CBPeripheralDelegate>
- (instancetype)initWithBridge:(MacBluetoothLEPacketClientBridge)bridge;
- (void)connectWithTarget:(NSString*)target
              serviceUuid:(NSString*)serviceUuid
              controlUuid:(NSString*)controlUuid
               statusUuid:(NSString*)statusUuid
     minReceivePacketSize:(NSUInteger)minReceivePacketSize
               generation:(uint64_t)generation;
- (void)disconnectWithReason:(NSString*)reason generation:(uint64_t)generation;
- (void)cancelCurrentConnection:(uint64_t)generation;
- (void)sendPacket:(NSData*)packet
              mode:(BluetoothPacketSendMode)mode
          deadline:(std::chrono::steady_clock::time_point)deadline
        generation:(uint64_t)generation;
- (void)flushPendingPacket;
- (void)invalidate;
@end

@implementation WPINetMacBluetoothLEPacketClient {
  MacBluetoothLEPacketClientBridge _bridge;
  dispatch_queue_t _queue;
  CBCentralManager* _central;
  CBPeripheral* _peripheral;
  NSMutableSet<NSUUID*>* _canceling;
  CBPeripheral* _waitingPeripheral;
  CBPeripheral* _nameCandidate;
  CBService* _service;
  CBCharacteristic* _controlCharacteristic;
  CBCharacteristic* _statusCharacteristic;
  NSString* _target;
  CBUUID* _serviceUuid;
  CBUUID* _controlUuid;
  CBUUID* _statusUuid;
  NSUInteger _minReceivePacketSize;
  NSData* _pendingPacket;
  std::chrono::steady_clock::time_point _pendingDeadline;
  BOOL _connectRequested;
}

- (instancetype)initWithBridge:(MacBluetoothLEPacketClientBridge)bridge {
  self = [super init];
  if (self != nil) {
    _bridge = bridge;
    _canceling = [NSMutableSet set];
    _queue =
        dispatch_queue_create("edu.wpi.first.wpinet.bluetooth", DISPATCH_QUEUE_SERIAL);
    dispatch_queue_set_specific(_queue, &MAC_BLUETOOTH_QUEUE_KEY,
                                (__bridge void*)self, nullptr);
    _central = [self centralManagerForQueue:_queue];
    _minReceivePacketSize = 0;
  }
  return self;
}

- (CBCentralManager*)centralManagerForQueue:(dispatch_queue_t)queue {
  return [[CBCentralManager alloc] initWithDelegate:self queue:queue];
}

- (void)connectWithTarget:(NSString*)target
              serviceUuid:(NSString*)serviceUuid
              controlUuid:(NSString*)controlUuid
               statusUuid:(NSString*)statusUuid
     minReceivePacketSize:(NSUInteger)minReceivePacketSize
               generation:(uint64_t)generation {
  dispatch_async(_queue, ^{
    if (!_bridge.IsCurrentGeneration(generation)) {
      return;
    }
    _bridge.generation = generation;
    _target = [target copy];
    _serviceUuid = [CBUUID UUIDWithString:serviceUuid];
    _controlUuid = [CBUUID UUIDWithString:controlUuid];
    _statusUuid = [CBUUID UUIDWithString:statusUuid];
    _minReceivePacketSize = minReceivePacketSize;
    _connectRequested = YES;
    _controlCharacteristic = nil;
    _statusCharacteristic = nil;
    _pendingPacket = nil;
    [self cancelActivePeripheral];
    [self startConnectIfReady];
  });
}

- (void)disconnectWithReason:(NSString*)reason generation:(uint64_t)generation {
  dispatch_async(_queue, ^{
    if (!_bridge.IsCurrentGeneration(generation)) {
      return;
    }
    _bridge.generation = generation;
    [_central stopScan];
    _connectRequested = NO;
    _target = nil;
    [self cancelActivePeripheral];
    _controlCharacteristic = nil;
    _statusCharacteristic = nil;
    _pendingPacket = nil;
    if (_bridge) {
      _bridge.SetDisconnected(ToString(reason));
    }
  });
}

- (void)cancelActivePeripheral {
  _nameCandidate = nil;
  _service = nil;
  _waitingPeripheral = nil;
  if (_peripheral != nil) {
    if (_central.state == CBManagerStatePoweredOn) {
      [_canceling addObject:_peripheral.identifier];
      [_central cancelPeripheralConnection:_peripheral];
    }
    _peripheral = nil;
  }
}

- (BOOL)finishCancellation:(CBPeripheral*)peripheral {
  if (![_canceling containsObject:peripheral.identifier]) {
    return NO;
  }
  [_canceling removeObject:peripheral.identifier];
  if ([_waitingPeripheral.identifier isEqual:peripheral.identifier]) {
    CBPeripheral* next = _waitingPeripheral;
    _waitingPeripheral = nil;
    [self connectPeripheral:next];
  }
  return YES;
}

- (void)cancelCurrentConnection:(uint64_t)generation {
  dispatch_block_t block = ^{
    if (generation != _bridge.generation) {
      return;
    }
    [_central stopScan];
    _connectRequested = NO;
    _target = nil;
    [self cancelActivePeripheral];
    _controlCharacteristic = nil;
    _statusCharacteristic = nil;
    _pendingPacket = nil;
  };
  if (dispatch_get_specific(&MAC_BLUETOOTH_QUEUE_KEY) == (__bridge void*)self) {
    block();
  } else {
    dispatch_async(_queue, block);
  }
}

- (void)sendPacket:(NSData*)packet
              mode:(BluetoothPacketSendMode)mode
          deadline:(std::chrono::steady_clock::time_point)deadline
        generation:(uint64_t)generation {
  dispatch_async(_queue, ^{
    // A caller can enqueue a send after a reconnect has overtaken it.
    if (generation != _bridge.generation ||
        !_bridge.IsCurrentGeneration(generation)) {
      return;
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      _bridge.FinishQueuedPacket();
      return;
    }
    if (_peripheral == nil || _controlCharacteristic == nil ||
        !_statusCharacteristic.isNotifying) {
      // Never silently drop an ordered write and admit newer controls.
      if (mode == BluetoothPacketSendMode::QUEUED) {
        _bridge.SetError(
            "Bluetooth GATT subscription lost before queued write");
      } else {
        _bridge.FinishQueuedPacket();
      }
      return;
    }
    NSUInteger maxWriteLength =
        [_peripheral maximumWriteValueLengthForType:
                         CBCharacteristicWriteWithoutResponse];
    if (packet.length > 512 || packet.length > maxWriteLength) {
      if (_bridge) {
        _bridge.SetError("Packet is larger than Bluetooth GATT write MTU");
      }
      return;
    }
    if (!_peripheral.canSendWriteWithoutResponse) {
      if (mode == BluetoothPacketSendMode::QUEUED) {
        _pendingPacket = packet;
        _pendingDeadline = deadline;
      } else {
        _bridge.FinishQueuedPacket();
      }
      return;
    }
    // Periodic control values are best effort: never retain stale robot state.
    [_peripheral writeValue:packet
          forCharacteristic:_controlCharacteristic
                       type:CBCharacteristicWriteWithoutResponse];
    if (_bridge) {
      _bridge.FinishQueuedPacket();
      _bridge.DidSendPacket();
    }
  });
}

- (void)flushPendingPacket {
  if (_pendingPacket == nil || !_peripheral.canSendWriteWithoutResponse) {
    return;
  }
  NSData* packet = _pendingPacket;
  _pendingPacket = nil;
  [self sendPacket:packet
              mode:BluetoothPacketSendMode::QUEUED
          deadline:_pendingDeadline
        generation:_bridge.generation];
}

- (void)peripheralIsReadyToSendWriteWithoutResponse:(CBPeripheral*)peripheral {
  if (peripheral == _peripheral) {
    [self flushPendingPacket];
  }
}

- (void)invalidate {
  // The C++ client is being destroyed. Clear its borrowed context before
  // returning, running inline if teardown is already on the delegate queue.
  dispatch_block_t block = ^{
    [_central stopScan];
    [self cancelActivePeripheral];
    _connectRequested = NO;
    _target = nil;
    _central.delegate = nil;
    _bridge = {};
    _controlCharacteristic = nil;
    _statusCharacteristic = nil;
    _pendingPacket = nil;
  };
  if (dispatch_get_specific(&MAC_BLUETOOTH_QUEUE_KEY) == (__bridge void*)self) {
    block();
  } else {
    dispatch_sync(_queue, block);
  }
}

- (void)startConnectIfReady {
  if (!_bridge || !_connectRequested) {
    return;
  }

  switch (_central.state) {
    case CBManagerStatePoweredOn:
      break;
    case CBManagerStatePoweredOff:
      _bridge.SetError("Bluetooth is powered off");
      return;
    case CBManagerStateUnsupported:
      _bridge.SetError("Bluetooth LE is unsupported on this Mac");
      return;
    case CBManagerStateUnauthorized:
      _bridge.SetError("Bluetooth permission was denied");
      return;
    default:
      _bridge.SetStatus("Waiting for Bluetooth to power on");
      return;
  }

  if (_target.length == 0) {
    _bridge.SetError("No Bluetooth target configured");
    return;
  }

  NSUUID* uuid = [[NSUUID alloc] initWithUUIDString:_target];
  if (uuid != nil) {
    NSArray<CBPeripheral*>* peripherals =
        [_central retrievePeripheralsWithIdentifiers:@[ uuid ]];
    if (peripherals.count > 0) {
      [self connectPeripheral:peripherals.firstObject];
      return;
    }
  }

  _bridge.SetStatus("Scanning for Bluetooth device");
  [_central scanForPeripheralsWithServices:nil
                                   options:@{
                                     CBCentralManagerScanOptionAllowDuplicatesKey : @NO
                                   }];
}

- (void)connectPeripheral:(CBPeripheral*)peripheral {
  if (!_bridge || !_connectRequested) {
    return;
  }
  [_central stopScan];
  // CoreBluetooth can reuse the same peripheral for a new connection. Wait
  // for its old terminal callback before attributing events to the new one.
  if ([_canceling containsObject:peripheral.identifier]) {
    _waitingPeripheral = peripheral;
    return;
  }
  _nameCandidate = nil;
  _peripheral = peripheral;
  _bridge.SetStatus("Connecting");
  [_central connectPeripheral:peripheral options:nil];
}

- (BOOL)peripheralMatchesTarget:(CBPeripheral*)peripheral
              advertisementData:(NSDictionary<NSString*, id>*)advertisementData {
  if (_target.length == 0) {
    return NO;
  }
  if (!_connectRequested) {
    return NO;
  }

  NSString* identifier = peripheral.identifier.UUIDString;
  if ([identifier caseInsensitiveCompare:_target] == NSOrderedSame) {
    return YES;
  }

  if ([[NSUUID alloc] initWithUUIDString:_target] != nil)
    return NO;
  NSString* advertisedName = advertisementData[CBAdvertisementDataLocalNameKey];
  NSString* name = advertisedName.length > 0 ? advertisedName : peripheral.name;
  if (name.length == 0) {
    return NO;
  }

  return [name caseInsensitiveCompare:_target] == NSOrderedSame ||
         [name hasPrefix:_target];
}

- (void)centralManagerDidUpdateState:(CBCentralManager*)central {
  if (central.state != CBManagerStatePoweredOn) {
    [_canceling removeAllObjects];
    _waitingPeripheral = nil;
  }
  [self startConnectIfReady];
}

- (void)centralManager:(CBCentralManager*)central
    didDiscoverPeripheral:(CBPeripheral*)peripheral
        advertisementData:(NSDictionary<NSString*, id>*)advertisementData
                     RSSI:(NSNumber*)RSSI {
  (void)central;
  (void)RSSI;
  if (_peripheral == nil && _waitingPeripheral == nil &&
      [self peripheralMatchesTarget:peripheral advertisementData:advertisementData]) {
    if ([peripheral.identifier.UUIDString caseInsensitiveCompare:_target] ==
        NSOrderedSame) {
      [self connectPeripheral:peripheral];
      return;
    }
    if (_nameCandidate) {
      if (![_nameCandidate.identifier isEqual:peripheral.identifier]) {
        _nameCandidate = nil;
        [_central stopScan];
        _bridge.SetError(
            "Ambiguous Bluetooth name; select a peripheral identifier");
      }
      return;
    }
    _nameCandidate = peripheral;
    uint64_t generation = _bridge.generation;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), _queue, ^{
      if (_bridge && _bridge.IsCurrentGeneration(generation) &&
          _nameCandidate == peripheral) {
        [self connectPeripheral:peripheral];
      }
    });
  }
}

- (void)centralManager:(CBCentralManager*)central
  didConnectPeripheral:(CBPeripheral*)peripheral {
  (void)central;
  if (peripheral != _peripheral) {
    return;
  }
  peripheral.delegate = self;
  // CoreBluetooth exposes L2CAP as NSStream, which does not preserve packet
  // boundaries. Use GATT unless the application protocol adds stream framing.
  [self discoverGattService];
}

- (void)centralManager:(CBCentralManager*)central
    didFailToConnectPeripheral:(CBPeripheral*)peripheral
                         error:(NSError*)error {
  (void)central;
  if ([self finishCancellation:peripheral] || peripheral != _peripheral) {
    return;
  }
  _connectRequested = NO;
  _target = nil;
  _peripheral = nil;
  _controlCharacteristic = nil;
  _statusCharacteristic = nil;
  _pendingPacket = nil;
  if (_bridge) {
    _bridge.SetError(std::format("Failed to connect Bluetooth device: {}",
                                 ToString(error)));
  }
}

- (void)centralManager:(CBCentralManager*)central
    didDisconnectPeripheral:(CBPeripheral*)peripheral
                      error:(NSError*)error {
  (void)central;
  if ([self finishCancellation:peripheral] || peripheral != _peripheral) {
    return;
  }
  _connectRequested = NO;
  _target = nil;
  _peripheral = nil;
  _controlCharacteristic = nil;
  _statusCharacteristic = nil;
  _pendingPacket = nil;
  if (_bridge) {
    if (error != nil) {
      _bridge.SetError(
          std::format("Bluetooth connection closed: {}", ToString(error)));
    } else {
      _bridge.SetDisconnected("Bluetooth connection closed");
    }
  }
}

- (void)discoverGattService {
  if (_peripheral == nil || _serviceUuid == nil) {
    if (_bridge) {
      _bridge.SetError("No Bluetooth GATT service configured");
    }
    return;
  }
  if (_bridge) {
    _bridge.SetStatus("Discovering Bluetooth GATT service");
  }
  [_peripheral discoverServices:@[ _serviceUuid ]];
}

- (void)peripheral:(CBPeripheral*)peripheral
    didModifyServices:(NSArray<CBService*>*)services {
  if (peripheral != _peripheral || !_service ||
      [services indexOfObjectIdenticalTo:_service] == NSNotFound)
    return;
  _service = nil;
  _controlCharacteristic = nil;
  _statusCharacteristic = nil;
  _pendingPacket = nil;
  if (_bridge)
    _bridge.SetError("Bluetooth services changed; reconnect");
}

- (void)peripheral:(CBPeripheral*)peripheral didDiscoverServices:(NSError*)error {
  if (peripheral != _peripheral) {
    return;
  }
  if (error != nil) {
    if (_bridge) {
      _bridge.SetError(
          std::format("Failed to discover Bluetooth GATT service: {}",
                      ToString(error)));
    }
    return;
  }

  for (CBService* service in peripheral.services) {
    if (service.isPrimary && [service.UUID isEqual:_serviceUuid]) {
      _service = service;
      if (_bridge) {
        _bridge.SetStatus("Discovering Bluetooth GATT characteristics");
      }
      [peripheral discoverCharacteristics:@[ _controlUuid, _statusUuid ]
                                forService:service];
      return;
    }
  }

  if (_bridge) {
    _bridge.SetError("Bluetooth GATT service was not found");
  }
}

- (void)peripheral:(CBPeripheral*)peripheral
    didDiscoverCharacteristicsForService:(CBService*)service
                                   error:(NSError*)error {
  if (peripheral != _peripheral || service != _service) {
    return;
  }
  if (error != nil) {
    if (_bridge) {
      _bridge.SetError(
          std::format("Failed to discover Bluetooth GATT characteristics: {}",
                      ToString(error)));
    }
    return;
  }

  _controlCharacteristic = nil;
  _statusCharacteristic = nil;
  _pendingPacket = nil;
  for (CBCharacteristic* characteristic in service.characteristics) {
    if (!_controlCharacteristic &&
        (characteristic.properties &
         CBCharacteristicPropertyWriteWithoutResponse) &&
        [characteristic.UUID isEqual:_controlUuid]) {
      _controlCharacteristic = characteristic;
    }
    if (!_statusCharacteristic &&
        (characteristic.properties & CBCharacteristicPropertyNotify) &&
        [characteristic.UUID isEqual:_statusUuid]) {
      _statusCharacteristic = characteristic;
    }
  }

  if (_controlCharacteristic == nil || _statusCharacteristic == nil) {
    if (_bridge) {
      _bridge.SetError("Bluetooth GATT packet characteristics were not found");
    }
    return;
  }

  if (_bridge) {
    _bridge.SetStatus("Enabling Bluetooth GATT notifications");
  }
  [peripheral setNotifyValue:YES forCharacteristic:_statusCharacteristic];
}

- (void)peripheral:(CBPeripheral*)peripheral
    didUpdateNotificationStateForCharacteristic:(CBCharacteristic*)characteristic
                                          error:(NSError*)error {
  if (peripheral != _peripheral) {
    return;
  }
  if (characteristic != _statusCharacteristic) {
    return;
  }
  if (error != nil) {
    if (_bridge) {
      _bridge.SetError(
          std::format("Failed to enable Bluetooth GATT notifications: {}",
                      ToString(error)));
    }
    return;
  }

  if (!characteristic.isNotifying && _bridge) {
    _bridge.SetError("Bluetooth GATT notification subscription lost");
    return;
  }
  if (characteristic.isNotifying && _bridge) {
    // CoreBluetooth exposes the write-without-response payload limit. Use it
    // to check the requested notification capacity since both use the same
    // three-byte ATT header.
    NSUInteger payloadMtu = [peripheral
        maximumWriteValueLengthForType:CBCharacteristicWriteWithoutResponse];
    payloadMtu = std::min<NSUInteger>(payloadMtu, 512);
    if (payloadMtu < _minReceivePacketSize) {
      _bridge.SetError(
          std::format("Bluetooth GATT MTU supports {} bytes; {} required",
                      payloadMtu, _minReceivePacketSize));
      return;
    }
    _bridge.SetConnected(BluetoothPacketTransport::GATT);
  }
}

- (void)peripheral:(CBPeripheral*)peripheral
    didUpdateValueForCharacteristic:(CBCharacteristic*)characteristic
                              error:(NSError*)error {
  if (peripheral != _peripheral) {
    return;
  }
  if (characteristic != _statusCharacteristic) {
    return;
  }
  if (error != nil) {
    if (_bridge) {
      _bridge.SetError(
          std::format("Bluetooth GATT notification failed: {}", ToString(error)));
    }
    return;
  }

  NSData* value = characteristic.value;
  NSUInteger capacity = [peripheral
      maximumWriteValueLengthForType:CBCharacteristicWriteWithoutResponse];
  if (characteristic.isNotifying && value.length > 0 && value.length <= 512 &&
      value.length <= capacity && _bridge) {
    _bridge.DidReceivePacket(
        {static_cast<const uint8_t*>(value.bytes), value.length},
        _bridge.generation);
  }
}

@end

std::shared_ptr<BluetoothLEPacketClient::Impl> BluetoothLEPacketClient::Impl::Create(
    uv::Loop& loop, PacketCallback packetCallback,
    StatusCallback statusCallback) {
  auto impl = std::make_shared<Impl>(loop, std::move(packetCallback),
                                     std::move(statusCallback));
  impl->m_exec = UvExecFunc::Create(loop);
  if (!impl->m_exec) {
    return nullptr;
  }
  impl->m_exec->wakeup.connect([](auto func) { func(); });
  MacBluetoothLEPacketClientBridge bridge;
  bridge.context = impl.get();
  bridge.isCurrentGeneration = [](void* context, uint64_t generation) {
    return static_cast<Impl*>(context)->IsCurrentGeneration(generation);
  };
  bridge.setStatus = [](void* context, std::string_view status,
                        uint64_t generation) {
    static_cast<Impl*>(context)->SetStatus(status, generation);
  };
  bridge.setError = [](void* context, std::string_view error,
                       uint64_t generation) {
    static_cast<Impl*>(context)->SetError(error, generation);
  };
  bridge.setConnected = [](void* context, BluetoothPacketTransport transport,
                           uint64_t generation) {
    static_cast<Impl*>(context)->SetConnected(transport, generation);
  };
  bridge.setDisconnected = [](void* context, std::string_view reason,
                              uint64_t generation) {
    static_cast<Impl*>(context)->SetDisconnected(reason, generation);
  };
  bridge.didReceivePacket = [](void* context,
                               std::span<const uint8_t> packet,
                               uint64_t generation) {
    static_cast<Impl*>(context)->DidReceivePacket(packet, generation);
  };
  bridge.didSendPacket = [](void* context, uint64_t generation) {
    static_cast<Impl*>(context)->DidSendPacket(generation);
  };
  bridge.finishQueuedPacket = [](void* context, uint64_t generation) {
    static_cast<Impl*>(context)->FinishQueuedPacket(generation);
  };
  impl->m_client =
      [[WPINetMacBluetoothLEPacketClient alloc] initWithBridge:bridge];
  return impl;
}

BluetoothLEPacketClient::Impl::Impl(uv::Loop& loop,
                                 PacketCallback packetCallback,
                                 StatusCallback statusCallback)
    : m_packetCallback{std::move(packetCallback)},
      m_statusCallback{std::move(statusCallback)} {
  (void)loop;
  m_status.supported = true;
  m_status.status = "Waiting for Bluetooth target";
}

BluetoothLEPacketClient::Impl::~Impl() {
  [m_client invalidate];
  m_client = nil;
  if (m_exec && !m_exec->IsClosing()) {
    auto exec = std::move(m_exec);
    exec->Send([exec] { exec->Close(); });
  }
}

bool BluetoothLEPacketClient::Impl::Connect(
    BluetoothLEPacketClientConfig config) {
  if (config.address.empty()) {
    SetRequestError("No Bluetooth target configured");
    return false;
  }
  if (config.gattServiceUuid.empty() ||
      config.gattControlCharacteristicUuid.empty() ||
      config.gattStatusCharacteristicUuid.empty()) {
    SetRequestError("No Bluetooth GATT UUIDs configured");
    return false;
  }

  uint64_t generation;
  uint64_t statusSequence;
  BluetoothLEPacketConnectionStatus snapshot;
  {
    std::scoped_lock lock{m_statusMutex};
    generation = ++m_connectGeneration;
    m_config = config;
    m_queuedPacket = false;
    m_status.targetAddress = config.address;
    m_status.addressType = config.addressType;
    m_status.targetConfigured = true;
    m_status.error.clear();
    m_status.status = "Connecting";
    m_status.transport = BluetoothPacketTransport::NONE;
    m_status.connecting = true;
    m_status.connected = false;
    snapshot = m_status;
    statusSequence = ++m_statusSequence;
  }
  auto self = shared_from_this();
  QueueStatus(snapshot, statusSequence);
  if (!IsCurrentGeneration(generation)) {
    return true;
  }

  [m_client connectWithTarget:ToNSString(config.address)
                  serviceUuid:ToNSString(config.gattServiceUuid)
                  controlUuid:ToNSString(config.gattControlCharacteristicUuid)
                   statusUuid:ToNSString(config.gattStatusCharacteristicUuid)
         minReceivePacketSize:config.minReceivePacketSize
                   generation:generation];
  return true;
}

void BluetoothLEPacketClient::Impl::Disconnect(std::string_view reason) {
  uint64_t generation;
  {
    std::scoped_lock lock{m_statusMutex};
    generation = ++m_connectGeneration;
  }
  [m_client disconnectWithReason:ToNSString(reason) generation:generation];
}

bool BluetoothLEPacketClient::Impl::Send(
    std::span<const uint8_t> packet, BluetoothPacketSendMode mode,
    std::chrono::steady_clock::time_point deadline) {
  if (packet.empty() || std::chrono::steady_clock::now() >= deadline) {
    return false;
  }

  bool tooLarge = false;
  uint64_t generation;
  {
    std::scoped_lock lock{m_statusMutex};
    if (!m_status.connected) {
      return false;
    }
    generation = m_connectGeneration;
    tooLarge = packet.size() > 512 || packet.size() > m_config.maxPacketSize;
    if (!tooLarge) {
      if (m_queuedPacket) {
        return false;
      }
      // Bound the dispatch queue too. A delayed delegate must not accumulate
      // best-effort control packets or let a command overtake one.
      m_queuedPacket = true;
    }
  }
  if (tooLarge) {
    // The inline error callback can release the public client.
    auto self = shared_from_this();
    SetError("Packet is larger than Bluetooth transport MTU", generation);
    return false;
  }

  NSData* data = [NSData dataWithBytes:packet.data() length:packet.size()];
  [m_client sendPacket:data mode:mode deadline:deadline generation:generation];
  return true;
}

BluetoothLEPacketConnectionStatus BluetoothLEPacketClient::Impl::GetStatus() const {
  std::scoped_lock lock{m_statusMutex};
  return m_status;
}

void BluetoothLEPacketClient::Impl::SetRequestError(std::string_view error) {
  UpdateStatus(m_connectGeneration, [&](auto& status) {
    status.error = error;
    if (!status.connecting && !status.connected) {
      status.status = error;
    }
  });
}

void BluetoothLEPacketClient::Impl::SetStatus(std::string_view status,
                                              uint64_t generation) {
  UpdateStatus(generation, [&](auto& current) { current.status = status; });
}

void BluetoothLEPacketClient::Impl::SetError(std::string_view error,
                                             uint64_t generation) {
  if (!IsCurrentGeneration(generation)) {
    return;
  }
  [m_client cancelCurrentConnection:generation];
  UpdateStatus(generation, [&](auto& status) {
    m_queuedPacket = false;
    status.error = error;
    status.status = error;
    status.connecting = false;
    status.connected = false;
    status.transport = BluetoothPacketTransport::NONE;
  });
}

void BluetoothLEPacketClient::Impl::SetConnected(
    BluetoothPacketTransport transport, uint64_t generation) {
  UpdateStatus(generation, [&](auto& status) {
    status.connecting = false;
    status.connected = true;
    status.transport = transport;
    status.status =
        transport == BluetoothPacketTransport::L2CAP ? "Connected (L2CAP)"
                                                      : "Connected (GATT)";
    status.error.clear();
  });
}

void BluetoothLEPacketClient::Impl::SetDisconnected(std::string_view reason,
                                                    uint64_t generation) {
  UpdateStatus(generation, [&](auto& status) {
    m_queuedPacket = false;
    status.connecting = false;
    status.connected = false;
    status.transport = BluetoothPacketTransport::NONE;
    status.status = reason;
  });
}

void BluetoothLEPacketClient::Impl::DidReceivePacket(
    std::span<const uint8_t> packet, uint64_t generation) {
  std::vector<uint8_t> packetCopy{packet.begin(), packet.end()};
  bool accepted = false;
  if (!UpdateStatus(generation,
                    [&](auto& status) {
                      if (status.connected) {
                        ++status.packetsReceived;
                        accepted = true;
                      }
                    }) ||
      !accepted) {
    return;
  }
  if (m_packetCallback) {
    m_exec->Send([weakSelf = weak_from_this(),
                  packetCopy = std::move(packetCopy), generation] {
      // Reconnect can overtake a notification queued on the loop.
      if (auto self = weakSelf.lock();
          self && generation == self->m_connectGeneration &&
          self->GetStatus().connected) {
        self->m_packetCallback(packetCopy);
      }
    });
  }
}

void BluetoothLEPacketClient::Impl::FinishQueuedPacket(uint64_t generation) {
  std::scoped_lock lock{m_statusMutex};
  if (generation == m_connectGeneration) {
    m_queuedPacket = false;
  }
}

void BluetoothLEPacketClient::Impl::DidSendPacket(uint64_t generation) {
  UpdateStatus(generation, [](auto& status) { ++status.packetsSent; });
}

void BluetoothLEPacketClient::Impl::QueueStatus(
    const BluetoothLEPacketConnectionStatus& snapshot, uint64_t sequence) {
  if (m_statusCallback) {
    m_exec->Send([weakSelf = weak_from_this(), snapshot, sequence] {
      auto self = weakSelf.lock();
      if (!self || self->m_shuttingDown ||
          sequence <= self->m_publishedStatusSequence) {
        return;
      }
      // Updates can enqueue out of order after releasing m_statusMutex.
      // Only the loop accesses the last published sequence.
      self->m_publishedStatusSequence = sequence;
      self->m_statusCallback(snapshot);
    });
  }
}

std::shared_ptr<BluetoothLEPacketClient> BluetoothLEPacketClient::Create(
    wpi::net::uv::Loop& loop, PacketCallback packetCallback,
    StatusCallback statusCallback) {
  auto impl = Impl::Create(loop, std::move(packetCallback),
                           std::move(statusCallback));
  if (!impl) {
    return nullptr;
  }
  return std::shared_ptr<BluetoothLEPacketClient>(
      new BluetoothLEPacketClient{std::move(impl)});
}

BluetoothLEPacketClient::BluetoothLEPacketClient(std::shared_ptr<Impl> impl)
    : m_impl{std::move(impl)} {}

BluetoothLEPacketClient::~BluetoothLEPacketClient() {
  m_impl->Shutdown();
}

bool BluetoothLEPacketClient::IsPairingSupported() {
  return false;
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout) {
  return ScanDevices(timeout, {});
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout, std::string_view stopOnTarget) {
  WPINetMacBluetoothLEDeviceScanner* scanner =
      [[WPINetMacBluetoothLEDeviceScanner alloc] init];
  return [scanner scanForDuration:timeout.count() / 1000.0
                     stopOnTarget:ToNSString(stopOnTarget)];
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout, std::string_view target,
    BluetoothAddressType) {
  return ScanDevices(timeout, target);
}

BluetoothLEPairingResult BluetoothLEPacketClient::PairDevice(
    std::string_view target, BluetoothAddressType) {
  return PairDevice(target);
}

BluetoothLEPairingResult BluetoothLEPacketClient::PairDevice(
    std::string_view target) {
  (void)target;
  BluetoothLEPairingResult result;
  result.supported = false;
  result.status =
      "macOS pairs Bluetooth LE devices during connection when required";
  return result;
}

std::string BluetoothLEPacketClient::UnpairDevice(std::string_view, BluetoothAddressType) {
  return "In System Settings > Bluetooth, choose Forget This Device for the XRP.";
}

bool BluetoothLEPacketClient::Connect(BluetoothLEPacketClientConfig config) {
  return m_impl->Connect(std::move(config));
}

void BluetoothLEPacketClient::Disconnect(std::string_view reason) {
  m_impl->Disconnect(reason);
}

bool BluetoothLEPacketClient::Send(std::span<const uint8_t> packet,
                                   BluetoothPacketSendMode mode) {
  return m_impl->Send(packet, mode);
}

bool BluetoothLEPacketClient::SendQueuedUntil(
    std::span<const uint8_t> packet,
    std::chrono::steady_clock::time_point deadline) {
  return m_impl->Send(packet, BluetoothPacketSendMode::QUEUED, deadline);
}

BluetoothLEPacketConnectionStatus BluetoothLEPacketClient::GetStatus() const {
  return m_impl->GetStatus();
}
