// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wpi::net::uv {
class Loop;
}  // namespace wpi::net::uv

namespace wpi::net {

/**
 * Bluetooth LE address type.
 */
enum class BluetoothAddressType { PUBLIC, RANDOM };

/**
 * Active Bluetooth packet transport.
 */
enum class BluetoothPacketTransport { NONE, L2CAP, GATT };

/**
 * Whether to retain a packet when the transport is busy.
 */
enum class BluetoothPacketSendMode { BEST_EFFORT, QUEUED };

/**
 * Discovered Bluetooth LE device.
 *
 * Linux and Windows report explicit pairing through paired and pairable.
 * macOS leaves both flags false and handles pairing during connection.
 */
struct BluetoothLEDeviceInfo {
  /** Connection target to copy into BluetoothLEPacketClientConfig::address. */
  std::string target;
  /** Display name, or an empty string if the device supplied none. */
  std::string name;
  /** Address type to use with this target on Linux and Windows. */
  BluetoothAddressType addressType = BluetoothAddressType::RANDOM;
  bool paired = false;
  bool pairable = false;
  /**
   * Service data seen during this scan, keyed by lowercase 128-bit UUID.
   * Values exclude the UUID. Only one value per UUID is retained. A later
   * report can replace earlier data. Empty for cached devices without a new
   * report.
   */
  std::map<std::string, std::vector<uint8_t>, std::less<>> serviceData{};
  /** A live advertising report was received during this scan. */
  bool advertisementReceived = false;
};

/**
 * Bluetooth LE device discovery result.
 */
struct BluetoothLEDeviceScanResult {
  /** Platform discovery support. Check error for failures during a scan. */
  bool supported = false;
  std::string status;
  std::string error;
  std::vector<BluetoothLEDeviceInfo> devices;
};

/**
 * Bluetooth LE pairing result.
 */
struct BluetoothLEPairingResult {
  bool supported = false;
  bool paired = false;
  std::string status;
  std::string error;
};

/**
 * Connection status for a Bluetooth LE packet client.
 */
struct BluetoothLEPacketConnectionStatus {
  bool supported = false;
  /** Stays true after disconnect so callers can still display the target. */
  bool targetConfigured = false;
  bool connecting = false;
  /** A native pairing request is awaiting completion on Linux or Windows. */
  bool pairing = false;
  /** The packet transport is ready. For GATT, notifications are enabled. */
  bool connected = false;
  BluetoothPacketTransport transport = BluetoothPacketTransport::NONE;
  std::string targetAddress;
  BluetoothAddressType addressType = BluetoothAddressType::RANDOM;
  std::string status;
  std::string error;
  /** Packets received over the lifetime of this client, across reconnects. */
  uint64_t packetsReceived = 0;
  /** Local transport writes counted across reconnects. */
  uint64_t packetsSent = 0;
};

/**
 * Connection configuration for a Bluetooth LE packet client.
 *
 * Use 128-bit UUID strings in 8-4-4-4-12 hex digit groups for portable GATT
 * configuration. Linux also needs these UUIDs when falling back from L2CAP.
 */
struct BluetoothLEPacketClientConfig {
  /**
   * Colon-separated Bluetooth address on Linux and Windows. On macOS, use the
   * peripheral identifier from discovery or a device name to scan for.
   */
  std::string address;
  /** Use the public or random address type reported by discovery. */
  BluetoothAddressType addressType = BluetoothAddressType::RANDOM;
  /**
   * Protocol/service multiplexer (PSM) of the peripheral's L2CAP service.
   * On Linux, supply either a SIG assignment (1–127), a dynamic SPSM
   * (128–255) freshly obtained from GATT for this connection, or zero
   * when using gattPsmCharacteristicUuid.
   */
  uint16_t psm = 0;
  /** UUID of the service containing both packet characteristics. */
  std::string gattServiceUuid;
  /** UUID of the characteristic for outgoing writes without response. */
  std::string gattControlCharacteristicUuid;
  /** UUID of the characteristic that delivers incoming notifications. */
  std::string gattStatusCharacteristicUuid;
  /**
   * Outgoing payload limit in bytes. The transport may impose a lower limit.
   * Linux also uses this size for its L2CAP receive buffer.
   */
  size_t maxPacketSize = 512;
  /**
   * On Linux, try the L2CAP PSM first and fall back to GATT if setup fails.
   * Windows and macOS use GATT.
   */
  bool preferL2CAP = true;
  /**
   * Required GATT notification payload capacity in bytes. Zero accepts any
   * negotiated size.
   */
  size_t minReceivePacketSize = 0;
  /**
   * Establish an OS bond during connection on Linux and Windows and use
   * encrypted packet transport. On macOS the peripheral must require
   * encryption on the notification subscription to trigger system pairing.
   */
  bool pairOnConnect = false;
  /**
   * Linux only. When preferL2CAP is true, read this characteristic from
   * gattServiceUuid on each connection instead of supplying psm. The value
   * must be a little-endian two-byte dynamic SPSM. Missing or unusable
   * metadata selects the packet characteristics in the same service.
   * Requires exclusive access to ATT. Empty preserves numeric mode.
   */
  std::string gattPsmCharacteristicUuid;

  /**
   * Compares all connection settings.
   *
   * @param other configuration to compare.
   * @return true if all settings are equal.
   */
  bool operator==(const BluetoothLEPacketClientConfig& other) const = default;
};

/**
 * Packet-oriented Bluetooth LE client for realtime control.
 *
 * This API is intended for periodic control values and occasional control
 * commands. Use BEST_EFFORT for values superseded by later packets, or QUEUED
 * to retain a single pending command while the transport is busy. Delivery and
 * timing depend on the platform Bluetooth stack and radio link.
 *
 * Each Send() submits one packet. Each packet callback receives the payload of
 * one GATT notification or one L2CAP packet. Both callbacks run on the supplied
 * libuv loop. When a client method updates status on that loop, the status
 * callback can run before the method returns.
 */
class BluetoothLEPacketClient {
 public:
  using PacketCallback = std::function<void(std::span<const uint8_t> packet)>;
  using StatusCallback =
      std::function<void(const BluetoothLEPacketConnectionStatus& status)>;

  /**
   * Creates a Bluetooth LE packet client.
   *
   * @param loop libuv loop used to marshal callbacks.
   * @param packetCallback callback invoked for received packets. The span is
   *        valid for the duration of the callback.
   * @param statusCallback optional callback for status snapshots, including
   *        changes to the packet counters.
   * @return client instance, or nullptr if the loop callback channel could not
   *         be created.
   */
  static std::shared_ptr<BluetoothLEPacketClient> Create(
      wpi::net::uv::Loop& loop, PacketCallback packetCallback,
      StatusCallback statusCallback = {});

  /**
   * Destroys the client and closes any active connection.
   */
  ~BluetoothLEPacketClient();

  BluetoothLEPacketClient(const BluetoothLEPacketClient&) = delete;
  BluetoothLEPacketClient& operator=(const BluetoothLEPacketClient&) = delete;

  /**
   * Returns whether this platform implementation supports explicit pairing.
   *
   * @return true if PairDevice() can pair devices on this platform.
   */
  static bool IsPairingSupported();

  /**
   * Scans for Bluetooth LE devices and blocks the caller until the scan ends.
   *
   * @param timeout active scan duration. With a zero duration, Linux and
   *        Windows return known devices and macOS runs a two-second scan.
   * @return scan result, including discovered connection targets.
   */
  static BluetoothLEDeviceScanResult ScanDevices(
      std::chrono::milliseconds timeout);

  /**
   * Scans until a live advertisement from a target is received or the scan
   * times out. Results can include other devices and cached entries. Only
   * serviceData received during this scan is included.
   *
   * @param timeout Maximum scan duration.
   * @param stopOnTarget Platform-specific address or peripheral identifier
   *                     from discovery. Empty requests the full scan.
   * @return Scan result, including any discovery error.
   */
  static BluetoothLEDeviceScanResult ScanDevices(
      std::chrono::milliseconds timeout, std::string_view stopOnTarget);

  /**
   * Scans for an advertisement from a typed address.
   * @param timeout Maximum scan duration.
   * @param stopOnTarget Address or peripheral identifier.
   * @param type Address type, ignored for opaque macOS identifiers.
   * @return Scan result, including any discovery error.
   */
  static BluetoothLEDeviceScanResult ScanDevices(
      std::chrono::milliseconds timeout, std::string_view stopOnTarget,
      BluetoothAddressType type);

  /**
   * Attempts to pair with a Bluetooth LE device and waits for the result.
   * Linux also marks the device trusted in BlueZ. On macOS, the system handles
   * pairing during connection when needed.
   *
   * @param target platform-specific device target from ScanDevices().
   * @return pairing result.
   */
  static BluetoothLEPairingResult PairDevice(std::string_view target);

  /**
   * Pairs with a specific typed Bluetooth LE address.
   * @param target Device address from discovery.
   * @param type Address type from discovery.
   * @return Pairing result or platform-specific instructions.
   */
  static BluetoothLEPairingResult PairDevice(std::string_view target,
                                             BluetoothAddressType type);

  /**
   * Forgets the local bond for the specified device. Run on a worker thread.
   * @param target device address from discovery.
   * @param type Bluetooth address type from discovery.
   * @return empty on success, or an error or platform-specific instructions.
   */
  static std::string UnpairDevice(std::string_view target,
                                  BluetoothAddressType type);

  /**
   * Starts connecting to a Bluetooth LE packet transport.
   *
   * A rejected request preserves the existing connection or connection attempt.
   * The validation error is available in GetStatus().error.
   *
   * Linux GATT requires exclusive ATT ownership. SPSM discovery reports a
   * busy channel without disconnecting other clients. Legacy numeric and
   * GATT-only recovery may disconnect all BlueZ profiles on the target.
   *
   * @param config connection configuration.
   * @return true if the request was accepted. Observe the connected status
   *         flag to determine when the transport is ready.
   */
  bool Connect(BluetoothLEPacketClientConfig config);

  /**
   * Disconnects the active connection, if any.
   *
   * @param reason status text to publish after disconnecting; may be empty.
   */
  void Disconnect(std::string_view reason = "Disconnected");

  /**
   * Sends one packet.
   *
   * Windows permits one outstanding GATT write. While it completes,
   * BEST_EFFORT returns false and QUEUED can reserve one waiting command
   * behind a BEST_EFFORT write.
   *
   * @param packet nonempty packet payload. The caller can reuse the buffer
   *        when Send() returns.
   * @param mode BEST_EFFORT may drop the packet if the transport is busy.
   *        QUEUED retains a single pending packet until it can be sent; newer
   *        packets cannot overtake it. Neither mode acknowledges peer receipt.
   * @return true if the packet was accepted for sending, false if rejected
   *         immediately. A deferred write can still fail or be dropped.
   */
  bool Send(
      std::span<const uint8_t> packet,
      BluetoothPacketSendMode mode = BluetoothPacketSendMode::BEST_EFFORT);

  /**
   * Queues one packet with the same ordering guarantees as QUEUED. The
   * client discards the packet if the deadline passes while it is waiting
   * to submit the write. Writes already submitted to the OS cannot be recalled.
   *
   * @param packet nonempty packet payload, copied if deferred.
   * @param deadline latest time to start the native write.
   * @return true if accepted for sending, false if rejected immediately.
   */
  bool SendQueuedUntil(std::span<const uint8_t> packet,
                       std::chrono::steady_clock::time_point deadline);

  /**
   * Reads the latest connection state. It can be newer than the snapshot
   * passed to a status callback waiting on the loop.
   *
   * @return a copy of the status and packet counters.
   */
  BluetoothLEPacketConnectionStatus GetStatus() const;

 private:
  class Impl;

  explicit BluetoothLEPacketClient(std::shared_ptr<Impl> impl);

  std::shared_ptr<Impl> m_impl;
};

}  // namespace wpi::net
