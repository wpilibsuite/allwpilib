// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

#include "wpi/halsim/xrp/XRP.hpp"
#include "wpi/halsim/xrp/XRPConnectionStatus.hpp"
#include "wpi/net/BluetoothLEPacketClient.hpp"
#include "wpi/net/uv/Async.hpp"
#include "wpi/net/uv/Buffer.hpp"
#include "wpi/net/uv/Loop.hpp"

namespace wpilibxrp {

using XRPBluetoothAddressType = wpi::net::BluetoothAddressType;

class HALSimXRP : public std::enable_shared_from_this<HALSimXRP> {
 public:
  using LoopFunc = std::function<void()>;
  using UvExecFunc = wpi::net::uv::Async<LoopFunc>;

  /**
   * Creates an XRP client that communicates directly with HAL simulation.
   *
   * @param loop event loop for Bluetooth communication and packet generation.
   */
  explicit HALSimXRP(wpi::net::uv::Loop& loop);
  /** Cancels HAL simulation callbacks and outstanding device commands. */
  ~HALSimXRP();
  HALSimXRP(const HALSimXRP&) = delete;
  HALSimXRP& operator=(const HALSimXRP&) = delete;

  bool Initialize();
  /**
   * Starts sending HAL outputs after each simulation periodic cycle and
   * connects to the configured Bluetooth target. A saved target is first
   * checked for availability. If busy, wait briefly for a live idle report.
   */
  void Start();
  /**
   * Saves the selected device and checks for a live in-use advertisement
   * before attempting the connection.
   *
   * @param address platform-specific Bluetooth target address.
   * @param type Bluetooth address type.
   * @param name Bluetooth device display name.
   */
  void ConnectBluetooth(std::string address, XRPBluetoothAddressType type,
                        std::string name = {});
  void DisconnectBluetooth();

  /** Clears an availability warning after a new device scan. */
  void ClearStartupBusyWarning();

  /**
   * Saves the optional label advertised by the current and future XRPs.
   *
   * @param label Up to eight printable ASCII characters. Empty clears it.
   * @return False if the label is invalid.
   */
  bool SetClientLabel(std::string_view label);

  /**
   * Queues a device name packet in sequence with periodic control packets.
   *
   * @param deviceName full Bluetooth name or suffix to send to the firmware.
   * @return Future indicating whether the firmware acknowledged saving the
   *         name. The future resolves false if the packet cannot be sent, the
   *         firmware rejects it, the acknowledgement times out, or the
   *         connection closes before the acknowledgement arrives.
   */
  std::future<bool> RenameBluetoothDevice(std::string_view deviceName);
  /**
   * Requests a five-second flash of the connected XRP's onboard LED.
   *
   * @return Future indicating whether the firmware acknowledged the request.
   *         Resolves false on rejection, timeout, disconnect, or send failure.
   */
  std::future<bool> Identify();

  XRPConnectionStatus GetConnectionStatus() const;

  /**
   * Gets a snapshot of the latest XRP control and status data.
   *
   * @return Current XRP control and status data.
   */
  XRPDataSnapshot GetDataSnapshot() const;

  /**
   * Remembers the Bluetooth target without starting a connection.
   *
   * @param address platform-specific Bluetooth target address.
   * @param type Bluetooth address type.
   * @param name Bluetooth device display name.
   */
  void RememberBluetoothTarget(std::string address,
                               XRPBluetoothAddressType type,
                               std::string name = {});

  void ParsePacket(std::span<const uint8_t> packet);

  const std::string& GetTargetAddress() const { return m_targetAddress; }
  XRPBluetoothAddressType GetTargetAddressType() const {
    return m_targetAddressType;
  }
  const std::string& GetTargetName() const { return m_targetName; }
  wpi::net::uv::Loop& GetLoop() { return m_loop; }

  UvExecFunc& GetExec() { return *m_exec; }

 private:
  friend struct HALSimXRPTest;

  XRP m_xrp;

  wpi::net::uv::Loop& m_loop;
  std::shared_ptr<UvExecFunc> m_exec;
  std::shared_ptr<wpi::net::BluetoothLEPacketClient> m_bluetoothClient;

  mutable std::mutex m_statusMutex;
  XRPConnectionStatus m_status;
  uint64_t m_availabilityId = 0;
  std::chrono::steady_clock::time_point m_handoffDeadline{};

  std::string m_settingsPath;
  std::string m_targetAddress;
  std::string m_targetName;
  XRPBluetoothAddressType m_targetAddressType = XRPBluetoothAddressType::RANDOM;

  int32_t m_simPeriodicAfterCallback = 0;

  static wpi::net::BluetoothLEPacketClientConfig MakeBluetoothConfig(
      std::string address, XRPBluetoothAddressType type);
  void QueueAvailabilityCheck();
  // Called with m_statusMutex held.
  std::chrono::milliseconds GetAvailabilityScanTimeout() const;
  void CheckAvailabilityOnLoop(uint64_t id);
  void FinishAvailabilityCheck(
      uint64_t id, const wpi::net::BluetoothLEDeviceScanResult& scan);
  void ConnectDirect(std::string address, XRPBluetoothAddressType type,
                     std::string name);
  void ConnectOnLoop(std::string address, XRPBluetoothAddressType type);
  void RecordControlPacketSent(std::span<const uint8_t> packet);
  void UpdateLatencyFromXRP(std::span<const uint8_t> packet);
  void UpdateCommandAckFromXRP(std::span<const uint8_t> packet);
  void SendClientLabelOnLoop();
  void SendStateToXRP(XRPControlData control);
  std::future<bool> QueueDeviceCommand(uint16_t fieldMask,
                                       std::string_view deviceName = {});
  void SendDeviceCommandOnLoop(uint16_t fieldMask, std::string_view deviceName,
                               std::chrono::steady_clock::time_point deadline,
                               std::shared_ptr<std::promise<bool>> result);
  void ArmCommandTimeout();
  void CheckPendingCommandTimeout();
  void CompletePendingCommand(bool success);
  bool SendPacketToXRP(std::span<wpi::net::uv::Buffer> sendBufs,
                       wpi::net::BluetoothPacketSendMode mode);
  void SetError(std::string_view error);
  wpi::net::uv::SimpleBufferPool<4>& GetBufferPool();
  std::mutex m_buffer_mutex;
  std::unordered_map<uint16_t, std::chrono::steady_clock::time_point>
      m_controlPacketSendTimes;
  std::deque<uint16_t> m_controlPacketSendOrder;
  std::optional<std::chrono::steady_clock::time_point> m_connectedAt;
  bool m_labelPending = false;
  // A disabled DS sample and acceptance of an ordered disabled write may
  // happen on different cycles when the command slot is occupied.
  struct StartupGate {
    bool sawDisabled = false;
    bool submitted = false;

    wpi::net::BluetoothPacketSendMode Prepare(bool& enabled) {
      using Mode = wpi::net::BluetoothPacketSendMode;
      if (submitted) {
        return Mode::BEST_EFFORT;
      }
      sawDisabled |= !enabled;
      enabled = false;
      return sawDisabled ? Mode::QUEUED : Mode::BEST_EFFORT;
    }
  };
  StartupGate m_startupGate;
  std::shared_ptr<std::promise<bool>> m_pendingCommandResult;
  std::chrono::steady_clock::time_point m_pendingCommandDeadline;
  uint16_t m_pendingCommandSeq = 0;
  uint16_t m_pendingCommandFieldMask = 0;
  uint16_t m_lastLatencyControlSeq = 0;
  bool m_haveLastLatencyControlSeq = false;
};

}  // namespace wpilibxrp
