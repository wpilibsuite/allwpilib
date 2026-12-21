// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#ifndef UNICODE
#define UNICODE
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "wpi/net/BluetoothLEPacketClient.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <combaseapi.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/base.h>

#include "../cpp/BluetoothAddress.hpp"
#include "../cpp/BluetoothGattWriteQueue.hpp"
#include "wpi/net/uv/Async.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/util/StringExtras.hpp"

#pragma comment(lib, "windowsapp")

namespace uv = wpi::net::uv;
namespace bt = winrt::Windows::Devices::Bluetooth;
namespace adv = bt::Advertisement;
namespace dev = winrt::Windows::Devices::Enumeration;
namespace foundation = winrt::Windows::Foundation;
namespace gatt = winrt::Windows::Devices::Bluetooth::GenericAttributeProfile;
namespace streams = winrt::Windows::Storage::Streams;

using namespace wpi::net;
using wpi::net::detail::BluetoothGattWriteQueue;

namespace {

constexpr const wchar_t* BLUETOOTH_DEVICE_ADDRESS_PROPERTY =
    L"System.Devices.Aep.DeviceAddress";
constexpr const wchar_t* BLUETOOTH_LE_ADDRESS_TYPE_PROPERTY =
    L"System.Devices.Aep.Bluetooth.Le.AddressType";
constexpr uint8_t BLUETOOTH_LE_ADDRESS_TYPE_PUBLIC = 0;
constexpr int GATT_SERVICE_DISCOVERY_ATTEMPTS = 3;
constexpr auto GATT_SERVICE_DISCOVERY_RETRY_DELAY = std::chrono::seconds{1};

winrt::Windows::Foundation::Collections::IVector<winrt::hstring>
GetBluetoothDeviceProperties() {
  return winrt::single_threaded_vector<winrt::hstring>(
      {winrt::hstring{BLUETOOTH_DEVICE_ADDRESS_PROPERTY},
       winrt::hstring{BLUETOOTH_LE_ADDRESS_TYPE_PROPERTY}});
}

std::string GetDeviceTarget(dev::DeviceInformation const& info) {
  try {
    auto properties = info.Properties();
    winrt::hstring addressProperty{BLUETOOTH_DEVICE_ADDRESS_PROPERTY};
    if (properties.HasKey(addressProperty)) {
      auto address = properties.Lookup(addressProperty);
      std::string target = detail::ExtractBluetoothAddress(
          winrt::to_string(winrt::unbox_value<winrt::hstring>(address)));
      if (!target.empty()) {
        return target;
      }
    }
  } catch (winrt::hresult_error const&) {
  }

  // Fall back to the address embedded in the device ID when the address
  // property is missing or unreadable.
  return detail::ExtractBluetoothAddress(winrt::to_string(info.Id()));
}

std::optional<BluetoothAddressType> GetDeviceAddressType(
    dev::DeviceInformation const& info) {
  try {
    auto properties = info.Properties();
    winrt::hstring addressTypeProperty{BLUETOOTH_LE_ADDRESS_TYPE_PROPERTY};
    if (properties.HasKey(addressTypeProperty)) {
      auto addressType =
          winrt::unbox_value<uint8_t>(properties.Lookup(addressTypeProperty));
      if (addressType == BLUETOOTH_LE_ADDRESS_TYPE_PUBLIC) {
        return BluetoothAddressType::PUBLIC;
      }
      if (addressType == 1) {
        return BluetoothAddressType::RANDOM;
      }
    }
  } catch (winrt::hresult_error const&) {
  }

  return std::nullopt;
}

bool DeviceMatchesTarget(dev::DeviceInformation const& info,
                         std::string_view target) {
  std::string deviceTarget = GetDeviceTarget(info);
  if (detail::ParseBluetoothAddress(target)) {
    return wpi::util::equals_lower(deviceTarget, target);
  }
  return winrt::to_string(info.Id()) == target ||
         winrt::to_string(info.Name()) == target;
}

winrt::guid ParseUuid(std::string_view uuid) {
  // CLSIDFromString expects a wide string with braces around the UUID.
  std::wstring wide{L"{"};
  wide.append(uuid.begin(), uuid.end());
  wide.push_back(L'}');

  GUID parsed{};
  if (FAILED(::CLSIDFromString(wide.c_str(), &parsed))) {
    return {};
  }
  return parsed;
}

bt::BluetoothAddressType ToWinrtBluetoothAddressType(
    BluetoothAddressType addressType) {
  return addressType == BluetoothAddressType::PUBLIC
             ? bt::BluetoothAddressType::Public
             : bt::BluetoothAddressType::Random;
}

std::string ToString(winrt::hresult_error const& error) {
  std::string result = winrt::to_string(error.message());
  if (result.empty()) {
    return std::format("HRESULT 0x{:08X}", static_cast<uint32_t>(error.code()));
  }
  return std::format("{} (HRESULT 0x{:08X})", result,
                     static_cast<uint32_t>(error.code()));
}

std::string GattServiceDiscoveryError(
    gatt::GattDeviceServicesResult const& result) {
  switch (result.Status()) {
    case gatt::GattCommunicationStatus::Success:
      return "Bluetooth GATT service was not found";
    case gatt::GattCommunicationStatus::Unreachable:
      return "Bluetooth GATT service discovery failed: device unreachable";
    case gatt::GattCommunicationStatus::AccessDenied:
      return "Bluetooth GATT service discovery failed: access denied";
    case gatt::GattCommunicationStatus::ProtocolError:
      if (auto error = result.ProtocolError()) {
        return std::format(
            "Bluetooth GATT service discovery failed: ATT error 0x{:02X}",
            error.Value());
      }
      return "Bluetooth GATT service discovery failed: protocol error";
    default:
      return std::format("Bluetooth GATT service discovery failed: status {}",
                         static_cast<int>(result.Status()));
  }
}

void EnsureWinrtApartment() {
  // Sends can arrive on application threads and discovery runs on a worker.
  // Keep the caller's COM apartment if it already has one.
  APTTYPE type;
  APTTYPEQUALIFIER qualifier;
  HRESULT hr = ::CoGetApartmentType(&type, &qualifier);
  if (SUCCEEDED(hr)) {
    return;
  }
  if (hr == CO_E_NOTINITIALIZED) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    return;
  }
  winrt::throw_hresult(hr);
}

streams::IBuffer ToBuffer(std::span<const uint8_t> packet) {
  streams::DataWriter writer;
  writer.WriteBytes(winrt::array_view<const uint8_t>{
      packet.data(), packet.data() + packet.size()});
  return writer.DetachBuffer();
}

std::vector<uint8_t> FromBuffer(streams::IBuffer const& buffer) {
  streams::DataReader reader = streams::DataReader::FromBuffer(buffer);
  std::vector<uint8_t> data(reader.UnconsumedBufferLength());
  if (!data.empty()) {
    reader.ReadBytes(
        winrt::array_view<uint8_t>{data.data(), data.data() + data.size()});
  }
  return data;
}

std::vector<dev::DeviceInformation> FindKnownBluetoothDevices() {
  auto devices = dev::DeviceInformation::FindAllAsync(
                     bt::BluetoothLEDevice::GetDeviceSelector(),
                     GetBluetoothDeviceProperties())
                     .get();
  std::vector<dev::DeviceInformation> result;
  result.reserve(devices.Size());
  for (auto const& info : devices) {
    result.emplace_back(info);
  }
  return result;
}

std::vector<dev::DeviceInformation> FindUnpairedBluetoothDevices() {
  auto devices =
      dev::DeviceInformation::FindAllAsync(
          bt::BluetoothLEDevice::GetDeviceSelectorFromPairingState(false),
          GetBluetoothDeviceProperties())
          .get();
  std::vector<dev::DeviceInformation> result;
  result.reserve(devices.Size());
  for (auto const& info : devices) {
    result.emplace_back(info);
  }
  return result;
}

void AppendUniqueDevice(std::vector<dev::DeviceInformation>* devices,
                        dev::DeviceInformation const& info) {
  std::string id = winrt::to_string(info.Id());
  auto duplicate =
      std::find_if(devices->begin(), devices->end(), [&](auto const& existing) {
        return winrt::to_string(existing.Id()) == id;
      });
  if (duplicate == devices->end()) {
    devices->emplace_back(info);
  } else {
    *duplicate = info;
  }
}

// DeviceInformation alone misses non-connectable advertisers. Collect live
// data and scan responses by radio address during the same scan window.
struct AdvertisementScan {
  std::mutex mutex;
  std::condition_variable cv;
  std::string stopOnTarget;
  std::optional<BluetoothAddressType> stopType;
  std::map<std::pair<std::string, BluetoothAddressType>, BluetoothLEDeviceInfo>
      devices;

  void Received(const adv::BluetoothLEAdvertisementReceivedEventArgs& args) {
    auto advertisement = args.Advertisement();
    auto address = detail::FormatBluetoothAddress(args.BluetoothAddress());
    auto name = winrt::to_string(advertisement.LocalName());
    std::scoped_lock lock{mutex};
    auto nativeType = args.BluetoothAddressType();
    if (nativeType != bt::BluetoothAddressType::Public &&
        nativeType != bt::BluetoothAddressType::Random) {
      return;
    }
    auto type = nativeType == bt::BluetoothAddressType::Public
                    ? BluetoothAddressType::PUBLIC
                    : BluetoothAddressType::RANDOM;
    auto& device = devices[{address, type}];
    device.target = address;
    device.addressType = type;
    if (!name.empty()) {
      device.name = std::move(name);
    }
    bool primary = args.AdvertisementType() !=
                   adv::BluetoothLEAdvertisementType::ScanResponse;
    if (primary) {
      device.advertisementReceived = true;
      device.serviceData.clear();
    }
    for (auto const& section : advertisement.DataSections()) {
      auto ad = section.DataType();
      if (ad == 0x16 || ad == 0x20 || ad == 0x21) {
        detail::MergeServiceData(device, ad, FromBuffer(section.Data()));
      }
    }
    // A scan response may contain only the name. Wait for the primary report.
    if (primary && (!stopType || *stopType == type) && !stopOnTarget.empty() &&
        wpi::util::equals_lower(address, stopOnTarget)) {
      stopOnTarget.clear();
      cv.notify_one();
    }
  }
};

dev::DeviceWatcher CreateBluetoothDeviceWatcher() {
  return dev::DeviceInformation::CreateWatcher(
      bt::BluetoothLEDevice::GetDeviceSelectorFromPairingState(false),
      GetBluetoothDeviceProperties(),
      dev::DeviceInformationKind::AssociationEndpoint);
}

void WaitForTarget(AdvertisementScan& reports,
                   std::chrono::milliseconds timeout) {
  auto deadline = std::chrono::steady_clock::now() + timeout;
  auto wait = [&] {
    std::unique_lock lock{reports.mutex};
    reports.cv.wait_until(lock, deadline,
                          [&] { return reports.stopOnTarget.empty(); });
  };

  // The advertisement watcher alone scans at a low duty cycle on Windows
  // and can miss every broadcast from a slow advertiser. Request the same
  // LE discovery as a full scan, but only a live primary advertisement
  // can satisfy the target check. Ignore cached device events.
  try {
    auto discovery = CreateBluetoothDeviceWatcher();
    discovery.Added([](auto const&, auto const&) {});
    discovery.Updated([](auto const&, auto const&) {});
    discovery.Removed([](auto const&, auto const&) {});
    discovery.Start();
    wait();
    discovery.Stop();
  } catch (const winrt::hresult_error&) {
    // Raw advertisements can still arrive without device enumeration.
    wait();
  }
}

struct BluetoothDeviceScanState {
  std::vector<dev::DeviceInformation> devices;
  std::vector<std::string> deviceIds;
  std::mutex mutex;
  std::condition_variable cv;
  bool stopped = false;
};

std::vector<dev::DeviceInformation> ScanBluetoothDevices(
    std::chrono::milliseconds timeout) {
  auto state = std::make_shared<BluetoothDeviceScanState>();

  auto watcher = CreateBluetoothDeviceWatcher();
  auto addedToken = watcher.Added(
      [state](dev::DeviceWatcher const&, dev::DeviceInformation const& info) {
        std::scoped_lock lock{state->mutex};
        std::string id = winrt::to_string(info.Id());
        if (std::find(state->deviceIds.begin(), state->deviceIds.end(), id) !=
            state->deviceIds.end()) {
          return;
        }
        state->deviceIds.emplace_back(std::move(id));
        state->devices.emplace_back(info);
      });
  auto updatedToken =
      watcher.Updated([state](dev::DeviceWatcher const&,
                              dev::DeviceInformationUpdate const& update) {
        std::scoped_lock lock{state->mutex};
        for (auto& info : state->devices) {
          if (info.Id() == update.Id()) {
            info.Update(update);
            break;
          }
        }
      });
  auto removedToken =
      watcher.Removed([state](dev::DeviceWatcher const&,
                              dev::DeviceInformationUpdate const& update) {
        std::scoped_lock lock{state->mutex};
        std::erase_if(state->devices, [&](auto const& info) {
          return info.Id() == update.Id();
        });
        std::erase(state->deviceIds, winrt::to_string(update.Id()));
      });
  auto stoppedToken =
      watcher.Stopped([state](dev::DeviceWatcher const&,
                              winrt::Windows::Foundation::IInspectable const&) {
        {
          std::scoped_lock lock{state->mutex};
          state->stopped = true;
        }
        state->cv.notify_all();
      });

  watcher.Start();
  {
    std::unique_lock lock{state->mutex};
    state->cv.wait_for(lock, timeout, [&] { return state->stopped; });
  }

  // EnumerationCompleted ends the initial list. The watcher can still report
  // changes until Stop takes effect and the Stopped callback runs.
  auto status = watcher.Status();
  if (status == dev::DeviceWatcherStatus::Started ||
      status == dev::DeviceWatcherStatus::EnumerationCompleted) {
    watcher.Stop();
  }
  if (status == dev::DeviceWatcherStatus::Started ||
      status == dev::DeviceWatcherStatus::EnumerationCompleted ||
      status == dev::DeviceWatcherStatus::Stopping) {
    std::unique_lock lock{state->mutex};
    state->cv.wait_for(lock, std::chrono::seconds{2},
                       [&] { return state->stopped; });
  }

  watcher.Added(addedToken);
  watcher.Updated(updatedToken);
  watcher.Removed(removedToken);
  watcher.Stopped(stoppedToken);

  std::scoped_lock lock{state->mutex};
  return state->devices;
}

}  // namespace

class BluetoothLEPacketClient::Impl
    : public std::enable_shared_from_this<BluetoothLEPacketClient::Impl> {
 public:
  using LoopFunc = std::function<void()>;
  using UvExecFunc = uv::Async<LoopFunc>;

  static std::shared_ptr<Impl> Create(uv::Loop& loop,
                                      PacketCallback packetCallback,
                                      StatusCallback statusCallback) {
    auto impl = std::make_shared<Impl>(loop, std::move(packetCallback),
                                       std::move(statusCallback));
    impl->m_exec = UvExecFunc::Create(loop);
    if (!impl->m_exec) {
      return nullptr;
    }
    impl->m_exec->wakeup.connect([](auto func) { func(); });
    return impl;
  }

  Impl(uv::Loop& loop, PacketCallback packetCallback,
       StatusCallback statusCallback)
      : m_loop{loop},
        m_packetCallback{std::move(packetCallback)},
        m_statusCallback{std::move(statusCallback)} {
    m_status.supported = true;
    m_status.status = "Waiting for Bluetooth address";
  }

  ~Impl() {
    ResetConnection();
    if (m_exec && !m_exec->IsClosing()) {
      auto exec = std::move(m_exec);
      exec->Send([exec] { exec->Close(); });
    }
  }

  bool Connect(BluetoothLEPacketClientConfig config) {
    if (config.address.empty()) {
      SetRequestError("No Bluetooth address configured");
      return false;
    }
    if (config.gattServiceUuid.empty() ||
        config.gattControlCharacteristicUuid.empty() ||
        config.gattStatusCharacteristicUuid.empty()) {
      SetRequestError("No Bluetooth GATT UUIDs configured");
      return false;
    }

    auto bluetoothAddress = detail::ParseBluetoothAddress(config.address);
    if (!bluetoothAddress) {
      SetRequestError(
          "Windows GATT requires a Bluetooth address of the form "
          "AA:BB:CC:DD:EE:FF");
      return false;
    }

    ResetConnection();
    uint64_t generation;
    uint64_t statusSequence;
    BluetoothLEPacketConnectionStatus snapshot;
    {
      std::scoped_lock lock{m_statusMutex};
      m_cancelConnect = false;
      generation = ++m_connectGeneration;
      m_config = config;
      m_status.targetAddress = config.address;
      m_status.addressType = config.addressType;
      m_status.targetConfigured = true;
      m_status.connecting = true;
      m_status.pairing = false;
      m_status.connected = false;
      m_status.transport = BluetoothPacketTransport::NONE;
      m_status.error.clear();
      m_status.status = "Connecting (GATT)";
      snapshot = m_status;
      statusSequence = ++m_statusSequence;
    }
    auto self = shared_from_this();
    QueueStatus(snapshot, statusSequence);
    if (IsConnectCanceled(generation)) {
      return true;
    }

    // WinRT discovery can block and cannot be interrupted. Each worker owns
    // its lifetime; generation checks discard results after cancellation.
    std::thread{[self, config = std::move(config),
                 bluetoothAddress = *bluetoothAddress, generation] {
      self->ConnectThreadMain(config, bluetoothAddress, generation);
    }}.detach();
    return true;
  }

  // Cancel native work without publishing an intermediate status during
  // connection replacement or destruction.
  void ResetConnection() {
    uint64_t generation;
    {
      std::scoped_lock lock{m_statusMutex};
      generation = CancelConnectionLocked();
    }
    m_connectCv.notify_all();
    ClearGattState(generation);
  }

  void Shutdown() {
    m_shuttingDown = true;
    ResetConnection();
  }

  void Disconnect(std::string_view reason) {
    uint64_t generation;
    uint64_t statusSequence;
    BluetoothLEPacketConnectionStatus snapshot;
    {
      std::scoped_lock lock{m_statusMutex};
      generation = CancelConnectionLocked();
      m_status.status = reason;
      snapshot = m_status;
      statusSequence = ++m_statusSequence;
    }
    m_connectCv.notify_all();
    ClearGattState(generation);
    QueueStatus(snapshot, statusSequence);
  }

  bool Send(std::span<const uint8_t> packet, BluetoothPacketSendMode mode,
            std::chrono::steady_clock::time_point deadline =
                std::chrono::steady_clock::time_point::max()) {
    if (packet.empty() || std::chrono::steady_clock::now() >= deadline) {
      return false;
    }

    gatt::GattCharacteristic controlCharacteristic{nullptr};
    bool tooLarge = false;
    uint64_t generation;
    {
      std::scoped_lock lock{m_statusMutex};
      if (!m_status.connected) {
        return false;
      }
      generation = m_connectGeneration;
      tooLarge = packet.size() > m_config.maxPacketSize;
    }
    if (tooLarge) {
      FailGeneration("Packet is larger than Bluetooth transport MTU",
                     generation);
      return false;
    }

    {
      std::scoped_lock lock{m_gattMutex};
      if (!m_controlCharacteristic || m_gattGeneration != generation ||
          IsConnectCanceled(generation)) {
        return false;
      }
      tooLarge = packet.size() > m_payloadMtu;
      if (!tooLarge) {
        switch (m_writeQueue.Submit(packet, mode, deadline)) {
          case BluetoothGattWriteQueue::Result::FULL:
            return false;
          case BluetoothGattWriteQueue::Result::QUEUED:
            return true;
          case BluetoothGattWriteQueue::Result::START:
            break;
        }
        controlCharacteristic = m_controlCharacteristic;
      }
    }
    if (tooLarge) {
      FailGeneration("Packet is larger than Bluetooth GATT write MTU",
                     generation);
      return false;
    }
    return StartGattWrite(packet, controlCharacteristic, generation, deadline);
  }

  BluetoothLEPacketConnectionStatus GetStatus() const {
    std::scoped_lock lock{m_statusMutex};
    return m_status;
  }

 private:
  // Caller holds m_statusMutex. Return the generation whose native state must
  // be released so cleanup cannot clear a concurrently installed connection.
  uint64_t CancelConnectionLocked() {
    m_cancelConnect = true;
    uint64_t generation = m_connectGeneration++;
    m_status.connecting = false;
    m_status.pairing = false;
    m_status.connected = false;
    m_status.transport = BluetoothPacketTransport::NONE;
    return generation;
  }

  bool StartGattWrite(std::span<const uint8_t> packet,
                      gatt::GattCharacteristic const& controlCharacteristic,
                      uint64_t generation,
                      std::chrono::steady_clock::time_point deadline) {
    try {
      EnsureWinrtApartment();
      auto buffer = ToBuffer(packet);
      if (std::chrono::steady_clock::now() >= deadline) {
        // Only QUEUED writes can expire. No other packet can wait behind one.
        std::scoped_lock lock{m_gattMutex};
        if (m_gattGeneration == generation) {
          m_writeQueue.Complete();
        }
        return false;
      }
      bool oversized;
      {
        std::scoped_lock lock{m_gattMutex};
        if (m_gattGeneration != generation || IsConnectCanceled(generation)) {
          return false;
        }
        oversized = packet.size() > m_payloadMtu;
      }
      if (oversized) {
        FailGeneration("Bluetooth GATT write capacity decreased", generation);
        return false;
      }
      auto writeOperation = controlCharacteristic.WriteValueAsync(
          buffer, gatt::GattWriteOption::WriteWithoutResponse);
      auto weak = weak_from_this();
      writeOperation.Completed(
          [weak, generation](
              foundation::IAsyncOperation<gatt::GattCommunicationStatus> const&
                  operation,
              foundation::AsyncStatus operationStatus) {
            auto self = weak.lock();
            if (!self || self->IsConnectCanceled(generation)) {
              return;
            }

            if (operationStatus == foundation::AsyncStatus::Canceled) {
              self->FailGeneration("Bluetooth GATT write was canceled",
                                   generation);
              return;
            }

            try {
              EnsureWinrtApartment();
              self->CompleteGattWrite(operation.GetResults(), generation);
            } catch (winrt::hresult_error const& error) {
              self->FailGeneration(
                  std::format("Bluetooth GATT write failed: {}",
                              ToString(error)),
                  generation);
            }
          });
      return true;
    } catch (winrt::hresult_error const& error) {
      FailGeneration(
          std::format("Bluetooth GATT write failed: {}", ToString(error)),
          generation);
    }
    return false;
  }

  bool IsConnectCanceled(uint64_t generation) const {
    return m_cancelConnect ||
           m_connectGeneration.load(std::memory_order_acquire) != generation;
  }

  void ConnectThreadMain(const BluetoothLEPacketClientConfig& config,
                         uint64_t bluetoothAddress, uint64_t generation) {
    try {
      EnsureWinrtApartment();

      winrt::guid serviceUuid = ParseUuid(config.gattServiceUuid);
      bt::BluetoothLEDevice device{nullptr};
      gatt::GattDeviceService service{nullptr};
      for (int attempt = 0; attempt < GATT_SERVICE_DISCOVERY_ATTEMPTS;
           ++attempt) {
        if (IsConnectCanceled(generation)) {
          return;
        }
        device = bt::BluetoothLEDevice::FromBluetoothAddressAsync(
                     bluetoothAddress,
                     ToWinrtBluetoothAddressType(config.addressType))
                     .get();
        if (IsConnectCanceled(generation)) {
          return;
        }
        if (!device) {
          FailGeneration("Bluetooth device was not found", generation);
          return;
        }

        if (config.pairOnConnect) {
          auto pairing = device.DeviceInformation().Pairing();
          if (!pairing.IsPaired()) {
            UpdateStatus([&](auto& status) {
              if (!IsConnectCanceled(generation)) {
                status.pairing = true;
                status.status = "Pairing";
              }
            });
            auto operation = pairing.PairAsync(
                dev::DevicePairingProtectionLevel::Encryption);
            // Disconnect or a replacement attempt cancels a pending OS prompt.
            while (operation.Status() == foundation::AsyncStatus::Started) {
              std::unique_lock lock{m_statusMutex};
              if (m_connectCv.wait_for(
                      lock, std::chrono::milliseconds{100},
                      [&] { return IsConnectCanceled(generation); })) {
                lock.unlock();
                operation.Cancel();
                return;
              }
            }
            auto result = operation.GetResults();
            if (IsConnectCanceled(generation)) {
              return;
            }
            if (result.Status() != dev::DevicePairingResultStatus::Paired &&
                result.Status() !=
                    dev::DevicePairingResultStatus::AlreadyPaired) {
              FailGeneration("Bluetooth pairing failed", generation);
              return;
            }
            UpdateStatus([&](auto& status) {
              if (!IsConnectCanceled(generation)) {
                status.pairing = false;
                status.status = "Connecting (GATT)";
              }
            });
          }
        }

        // A pairing operation can resolve a private address. Do not carry
        // the previous address across a change in identity.
        if (device.BluetoothAddress() != bluetoothAddress ||
            device.BluetoothAddressType() !=
                ToWinrtBluetoothAddressType(config.addressType)) {
          FailGeneration("Bluetooth identity changed; rescan the device",
                         generation);
          return;
        }
        auto servicesResult =
            device
                .GetGattServicesForUuidAsync(serviceUuid,
                                             bt::BluetoothCacheMode::Uncached)
                .get();
        if (IsConnectCanceled(generation)) {
          return;
        }
        auto status = servicesResult.Status();
        if (status == gatt::GattCommunicationStatus::Success &&
            servicesResult.Services().Size() != 0) {
          service = servicesResult.Services().GetAt(0);
          break;
        }

        // Windows may still be establishing the link or refreshing services
        // on first use and after a peripheral reboot. Retry these results,
        // but leave permission and ATT protocol failures visible immediately.
        if ((status != gatt::GattCommunicationStatus::Unreachable &&
             status != gatt::GattCommunicationStatus::Success) ||
            attempt + 1 == GATT_SERVICE_DISCOVERY_ATTEMPTS) {
          FailGeneration(GattServiceDiscoveryError(servicesResult), generation);
          return;
        }
        device = nullptr;
        UpdateStatus([&](auto& current) {
          if (!IsConnectCanceled(generation)) {
            current.status = "Retrying Bluetooth GATT service discovery";
          }
        });
        std::unique_lock lock{m_statusMutex};
        if (m_connectCv.wait_for(lock, GATT_SERVICE_DISCOVERY_RETRY_DELAY, [&] {
              return IsConnectCanceled(generation);
            })) {
          return;
        }
      }

      auto weak = weak_from_this();
      auto servicesChanged = device.GattServicesChanged(
          winrt::auto_revoke, [weak, generation](auto const&, auto const&) {
            if (auto self = weak.lock()) {
              self->FailGeneration("Bluetooth services changed; reconnect",
                                   generation);
            }
          });
      winrt::guid controlUuid = ParseUuid(config.gattControlCharacteristicUuid);
      winrt::guid statusUuid = ParseUuid(config.gattStatusCharacteristicUuid);

      auto controlResult =
          service
              .GetCharacteristicsForUuidAsync(controlUuid,
                                              bt::BluetoothCacheMode::Uncached)
              .get();
      if (IsConnectCanceled(generation)) {
        return;
      }
      auto statusResult = service
                              .GetCharacteristicsForUuidAsync(
                                  statusUuid, bt::BluetoothCacheMode::Uncached)
                              .get();
      if (IsConnectCanceled(generation)) {
        return;
      }
      if (controlResult.Status() != gatt::GattCommunicationStatus::Success ||
          statusResult.Status() != gatt::GattCommunicationStatus::Success ||
          controlResult.Characteristics().Size() == 0 ||
          statusResult.Characteristics().Size() == 0) {
        FailGeneration("Bluetooth GATT packet characteristics were not found",
                       generation);
        return;
      }

      auto select = [](auto const& result,
                       gatt::GattCharacteristicProperties property) {
        for (auto const& characteristic : result.Characteristics()) {
          if ((characteristic.CharacteristicProperties() & property) ==
              property) {
            return characteristic;
          }
        }
        return gatt::GattCharacteristic{nullptr};
      };
      auto controlCharacteristic =
          select(controlResult,
                 gatt::GattCharacteristicProperties::WriteWithoutResponse);
      auto statusCharacteristic =
          select(statusResult, gatt::GattCharacteristicProperties::Notify);
      if (!controlCharacteristic || !statusCharacteristic) {
        FailGeneration(
            "Bluetooth GATT requires Write Without Response and Notify",
            generation);
        return;
      }
      if (config.pairOnConnect) {
        controlCharacteristic.ProtectionLevel(
            gatt::GattProtectionLevel::EncryptionRequired);
        statusCharacteristic.ProtectionLevel(
            gatt::GattProtectionLevel::EncryptionRequired);
      }

      if (IsConnectCanceled(generation)) {
        return;
      }
      // Install the receiver before enabling notifications on the peripheral
      // so it can deliver a packet as soon as the subscription takes effect.
      auto valueChanged = statusCharacteristic.ValueChanged(
          winrt::auto_revoke,
          [weak, generation](gatt::GattCharacteristic const&,
                             gatt::GattValueChangedEventArgs const& args) {
            if (auto self = weak.lock();
                self && !self->IsConnectCanceled(generation)) {
              self->DidReceivePacket(args.CharacteristicValue(), generation);
            }
          });

      auto connectionChanged = device.ConnectionStatusChanged(
          winrt::auto_revoke,
          [weak, generation](bt::BluetoothLEDevice const& sender,
                             foundation::IInspectable const&) {
            if (auto self = weak.lock();
                self && sender.ConnectionStatus() ==
                            bt::BluetoothConnectionStatus::Disconnected) {
              self->FailGeneration("Bluetooth connection closed", generation);
            }
          });

      auto session = service.Session();
      auto pduChanged = session.MaxPduSizeChanged(
          winrt::auto_revoke,
          [weak, generation, minimum = config.minReceivePacketSize](
              gatt::GattSession const& sender, auto const&) {
            if (auto self = weak.lock();
                self && !self->IsConnectCanceled(generation)) {
              auto capacity = detail::GattValueCapacity(sender.MaxPduSize());
              if (capacity < minimum) {
                self->FailGeneration(
                    "Bluetooth GATT receive capacity decreased", generation);
                return;
              }
              std::scoped_lock lock{self->m_gattMutex};
              if (self->m_gattGeneration == generation) {
                self->m_payloadMtu = capacity;
              }
            }
          });
      auto notifyStatus =
          statusCharacteristic
              .WriteClientCharacteristicConfigurationDescriptorAsync(
                  gatt::GattClientCharacteristicConfigurationDescriptorValue::
                      Notify)
              .get();
      if (IsConnectCanceled(generation)) {
        return;
      }
      if (notifyStatus != gatt::GattCommunicationStatus::Success) {
        FailGeneration("Failed to enable Bluetooth GATT notifications",
                       generation);
        return;
      }

      // The ATT write command and notification each use one byte for the
      // opcode and two for the characteristic handle.
      size_t payloadMtu = detail::GattValueCapacity(session.MaxPduSize());
      if (payloadMtu < config.minReceivePacketSize) {
        FailGeneration(
            std::format("Bluetooth GATT MTU supports {} bytes; {} required",
                        payloadMtu, config.minReceivePacketSize),
            generation);
        return;
      }

      {
        std::scoped_lock lock{m_gattMutex};
        if (IsConnectCanceled(generation)) {
          return;
        }
        m_session = session;
        m_servicesChanged = std::move(servicesChanged);
        m_pduChanged = std::move(pduChanged);
        m_device = device;
        m_controlCharacteristic = controlCharacteristic;
        m_statusCharacteristic = statusCharacteristic;
        m_valueChanged = std::move(valueChanged);
        m_connectionChanged = std::move(connectionChanged);
        m_gattGeneration = generation;
        m_writeQueue = {};
        m_payloadMtu = payloadMtu;
      }

      // Close the race with a capacity event during installation.
      if (detail::GattValueCapacity(session.MaxPduSize()) != payloadMtu) {
        FailGeneration("Bluetooth GATT capacity changed during setup",
                       generation);
        return;
      }
      if (device.ConnectionStatus() ==
          bt::BluetoothConnectionStatus::Disconnected) {
        FailGeneration("Bluetooth connection closed", generation);
        return;
      }

      UpdateStatus([&](auto& status) {
        if (IsConnectCanceled(generation)) {
          return;
        }
        status.connecting = false;
        status.connected = true;
        status.transport = BluetoothPacketTransport::GATT;
        status.status = "Connected (GATT)";
        status.error.clear();
      });
    } catch (winrt::hresult_error const& error) {
      FailGeneration(
          std::format("Bluetooth GATT connection failed: {}", ToString(error)),
          generation);
    }
  }

  void DidReceivePacket(streams::IBuffer const& buffer, uint64_t generation) {
    std::vector<uint8_t> packet = FromBuffer(buffer);
    {
      std::scoped_lock lock{m_gattMutex};
      if (m_gattGeneration != generation || packet.empty() ||
          packet.size() > m_payloadMtu) {
        return;
      }
    }
    bool accepted = false;
    UpdateStatus([&](auto& status) {
      if (!IsConnectCanceled(generation) && status.connected) {
        ++status.packetsReceived;
        accepted = true;
      }
    });
    if (!accepted) {
      return;
    }
    if (m_packetCallback) {
      m_exec->Send([weakSelf = weak_from_this(), packet = std::move(packet),
                    generation] {
        // Reconnect can overtake a notification queued on the loop.
        if (auto self = weakSelf.lock(); self && !self->m_shuttingDown &&
                                         !self->IsConnectCanceled(generation)) {
          self->m_packetCallback(packet);
        }
      });
    }
  }

  void CompleteGattWrite(gatt::GattCommunicationStatus writeStatus,
                         uint64_t generation) {
    if (IsConnectCanceled(generation)) {
      return;
    }
    if (writeStatus != gatt::GattCommunicationStatus::Success) {
      FailGeneration("Bluetooth GATT write failed", generation);
      return;
    }

    std::chrono::steady_clock::time_point deadline;
    std::vector<uint8_t> pending;
    gatt::GattCharacteristic characteristic{nullptr};
    {
      std::scoped_lock lock{m_gattMutex};
      if (m_gattGeneration != generation || IsConnectCanceled(generation)) {
        return;
      }
      pending = m_writeQueue.Complete(&deadline);
      if (!pending.empty()) {
        characteristic = m_controlCharacteristic;
      }
    }
    UpdateStatus([&](auto& current) {
      if (!IsConnectCanceled(generation) && current.connected) {
        ++current.packetsSent;
      }
    });
    if (!pending.empty() && !IsConnectCanceled(generation)) {
      StartGattWrite(pending, characteristic, generation, deadline);
    }
  }

  void FailGeneration(std::string_view error, uint64_t generation) {
    uint64_t statusSequence;
    BluetoothLEPacketConnectionStatus snapshot;
    {
      std::scoped_lock lock{m_statusMutex};
      if (m_cancelConnect ||
          m_connectGeneration.load(std::memory_order_acquire) != generation) {
        return;
      }
      ++m_connectGeneration;
      m_status.error = error;
      m_status.status = error;
      m_status.connecting = false;
      m_status.pairing = false;
      m_status.connected = false;
      m_status.transport = BluetoothPacketTransport::NONE;
      snapshot = m_status;
      statusSequence = ++m_statusSequence;
    }

    ClearGattState(generation);
    m_connectCv.notify_all();
    QueueStatus(snapshot, statusSequence);
  }

  void ClearGattState(uint64_t generation) {
    // Detach this connection's handlers and objects under the lock. Keep the
    // objects alive while removing their WinRT event handlers outside the lock.
    gatt::GattSession session{nullptr};
    bt::BluetoothLEDevice::GattServicesChanged_revoker servicesChanged;
    gatt::GattSession::MaxPduSizeChanged_revoker pduChanged;
    gatt::GattCharacteristic::ValueChanged_revoker valueChanged;
    bt::BluetoothLEDevice::ConnectionStatusChanged_revoker connectionChanged;
    bt::BluetoothLEDevice device{nullptr};
    gatt::GattCharacteristic controlCharacteristic{nullptr};
    gatt::GattCharacteristic statusCharacteristic{nullptr};
    {
      std::scoped_lock lock{m_gattMutex};
      if (m_gattGeneration != generation) {
        return;
      }
      session = std::exchange(m_session, nullptr);
      servicesChanged = std::move(m_servicesChanged);
      pduChanged = std::move(m_pduChanged);
      valueChanged = std::move(m_valueChanged);
      connectionChanged = std::move(m_connectionChanged);
      device = std::exchange(m_device, nullptr);
      controlCharacteristic = std::exchange(m_controlCharacteristic, nullptr);
      statusCharacteristic = std::exchange(m_statusCharacteristic, nullptr);
      m_writeQueue = {};
      m_payloadMtu = 0;
      m_gattGeneration = 0;
    }
    servicesChanged.revoke();
    pduChanged.revoke();
    valueChanged.revoke();
    connectionChanged.revoke();
  }

  void SetRequestError(std::string_view error) {
    UpdateStatus([&](auto& status) {
      status.error = error;
      if (!status.connecting && !status.connected) {
        status.status = error;
      }
    });
  }

  void QueueStatus(const BluetoothLEPacketConnectionStatus& snapshot,
                   uint64_t sequence) {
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

  template <typename F>
  void UpdateStatus(F&& func) {
    uint64_t sequence;
    BluetoothLEPacketConnectionStatus snapshot;
    {
      std::scoped_lock lock{m_statusMutex};
      func(m_status);
      snapshot = m_status;
      sequence = ++m_statusSequence;
    }
    QueueStatus(snapshot, sequence);
  }

  uv::Loop& m_loop;
  PacketCallback m_packetCallback;
  StatusCallback m_statusCallback;
  std::shared_ptr<UvExecFunc> m_exec;

  mutable std::mutex m_statusMutex;
  std::condition_variable m_connectCv;
  BluetoothLEPacketConnectionStatus m_status;
  uint64_t m_statusSequence = 0;
  uint64_t m_publishedStatusSequence = 0;
  BluetoothLEPacketClientConfig m_config;

  std::mutex m_gattMutex;
  bt::BluetoothLEDevice m_device{nullptr};
  gatt::GattCharacteristic m_controlCharacteristic{nullptr};
  gatt::GattCharacteristic m_statusCharacteristic{nullptr};
  gatt::GattSession m_session{nullptr};
  bt::BluetoothLEDevice::GattServicesChanged_revoker m_servicesChanged;
  gatt::GattSession::MaxPduSizeChanged_revoker m_pduChanged;
  gatt::GattCharacteristic::ValueChanged_revoker m_valueChanged;
  bt::BluetoothLEDevice::ConnectionStatusChanged_revoker m_connectionChanged;
  size_t m_payloadMtu = 0;
  BluetoothGattWriteQueue m_writeQueue;
  uint64_t m_gattGeneration = 0;

  std::atomic_bool m_shuttingDown{false};
  std::atomic_bool m_cancelConnect{false};
  std::atomic<uint64_t> m_connectGeneration{0};
};

std::shared_ptr<BluetoothLEPacketClient> BluetoothLEPacketClient::Create(
    wpi::net::uv::Loop& loop, PacketCallback packetCallback,
    StatusCallback statusCallback) {
  auto impl =
      Impl::Create(loop, std::move(packetCallback), std::move(statusCallback));
  if (!impl) {
    return nullptr;
  }
  return std::shared_ptr<BluetoothLEPacketClient>(
      new BluetoothLEPacketClient{std::move(impl)});
}

BluetoothLEPacketClient::BluetoothLEPacketClient(std::shared_ptr<Impl> impl)
    : m_impl{std::move(impl)} {}

BluetoothLEPacketClient::~BluetoothLEPacketClient() {
  if (m_impl) {
    m_impl->Shutdown();
  }
}

bool BluetoothLEPacketClient::IsPairingSupported() {
  return true;
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout) {
  return ScanDevices(timeout, {});
}

static BluetoothLEDeviceScanResult ScanWindowsDevices(
    std::chrono::milliseconds timeout, std::string_view stopOnTarget,
    std::optional<BluetoothAddressType> type) {
  BluetoothLEDeviceScanResult result;
  result.supported = true;
  try {
    EnsureWinrtApartment();
    bool targeted = !stopOnTarget.empty() && timeout.count() > 0;
    auto devices = targeted ? std::vector<dev::DeviceInformation>{}
                            : FindKnownBluetoothDevices();
    auto reports = std::make_shared<AdvertisementScan>();
    reports->stopOnTarget = stopOnTarget;
    reports->stopType = type;
    if (timeout > std::chrono::milliseconds{0}) {
      adv::BluetoothLEAdvertisementWatcher watcher{nullptr};
      adv::BluetoothLEAdvertisementWatcher::Received_revoker received;
      try {
        watcher = adv::BluetoothLEAdvertisementWatcher{};
        watcher.ScanningMode(adv::BluetoothLEScanningMode::Active);
        received = watcher.Received(winrt::auto_revoke,
                                    [reports](auto const&, auto const& args) {
                                      try {
                                        reports->Received(args);
                                      } catch (const winrt::hresult_error&) {
                                        // The radio may disappear during
                                        // discovery.
                                      }
                                    });
        watcher.Start();
      } catch (const winrt::hresult_error&) {
        // Keep ordinary device discovery available without raw reports.
        watcher = nullptr;
      }
      if (targeted) {
        if (watcher) {
          WaitForTarget(*reports, timeout);
        }
      } else {
        for (auto const& info : ScanBluetoothDevices(timeout)) {
          AppendUniqueDevice(&devices, info);
        }
      }
      if (watcher) {
        watcher.Stop();
      }
    }
    std::scoped_lock lock{reports->mutex};
    for (auto const& info : devices) {
      std::string target = GetDeviceTarget(info);
      if (target.empty()) {
        continue;
      }

      auto addressType = GetDeviceAddressType(info);
      if (!addressType) {
        continue;
      }
      auto pairing = info.Pairing();
      auto& device = result.devices.emplace_back(
          std::move(target), winrt::to_string(info.Name()), *addressType,
          pairing.IsPaired(), pairing.CanPair());
      if (auto it = reports->devices.find({device.target, device.addressType});
          it != reports->devices.end()) {
        if (!it->second.name.empty()) {
          device.name = std::move(it->second.name);
        }
        device.addressType = it->second.addressType;
        device.advertisementReceived = it->second.advertisementReceived;
        device.serviceData = std::move(it->second.serviceData);
        reports->devices.erase(it);
      }
    }
    for (auto& [address, device] : reports->devices) {
      if (targeted || !device.serviceData.empty()) {
        result.devices.emplace_back(std::move(device));
      }
    }

    std::ranges::stable_sort(result.devices, {}, [](const auto& device) {
      return std::tie(device.name.empty() ? device.target : device.name,
                      device.target);
    });
    result.status = std::format("Discovered {} Bluetooth LE devices",
                                result.devices.size());
  } catch (winrt::hresult_error const& error) {
    result.error =
        std::format("Bluetooth LE device scan failed: {}", ToString(error));
  }
  return result;
}

BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout, std::string_view target) {
  return ScanWindowsDevices(timeout, target, std::nullopt);
}
BluetoothLEDeviceScanResult BluetoothLEPacketClient::ScanDevices(
    std::chrono::milliseconds timeout, std::string_view target,
    BluetoothAddressType type) {
  return ScanWindowsDevices(timeout, target, type);
}

static BluetoothLEPairingResult PairWindowsDevice(
    std::string_view target, std::optional<BluetoothAddressType> type) {
  BluetoothLEPairingResult result;
  result.supported = true;
  try {
    EnsureWinrtApartment();
    auto devices = FindKnownBluetoothDevices();
    for (auto const& info : FindUnpairedBluetoothDevices()) {
      AppendUniqueDevice(&devices, info);
    }
    auto matches = [&](auto const& info) {
      auto addressType = GetDeviceAddressType(info);
      return addressType && (!type || addressType == type) &&
             DeviceMatchesTarget(info, target);
    };
    if (std::ranges::count_if(devices, matches) > 1) {
      result.error = "Ambiguous Bluetooth target";
      return result;
    }
    for (auto const& info : devices) {
      if (!matches(info)) {
        continue;
      }

      if (info.Pairing().IsPaired()) {
        result.paired = true;
        result.status = "Bluetooth device is already paired";
        return result;
      }
      if (!info.Pairing().CanPair()) {
        result.error = "Bluetooth device is not pairable";
        return result;
      }

      auto pairResult = info.Pairing().PairAsync().get();
      auto status = pairResult.Status();
      result.paired = status == dev::DevicePairingResultStatus::Paired ||
                      status == dev::DevicePairingResultStatus::AlreadyPaired;
      if (result.paired) {
        result.status = "Bluetooth device paired";
      } else {
        result.error = "Bluetooth pairing failed";
      }
      return result;
    }

    result.error = "Bluetooth device was not found";
  } catch (winrt::hresult_error const& error) {
    result.error = std::format("Bluetooth pairing failed: {}", ToString(error));
  }
  return result;
}

BluetoothLEPairingResult BluetoothLEPacketClient::PairDevice(
    std::string_view target) {
  return PairWindowsDevice(target, std::nullopt);
}
BluetoothLEPairingResult BluetoothLEPacketClient::PairDevice(
    std::string_view target, BluetoothAddressType type) {
  return PairWindowsDevice(target, type);
}

std::string BluetoothLEPacketClient::UnpairDevice(std::string_view target,
                                                  BluetoothAddressType type) {
  if (!detail::ParseBluetoothAddress(target)) {
    return "Select the XRP by Bluetooth address to forget its bond.";
  }
  try {
    EnsureWinrtApartment();
    auto devices = FindKnownBluetoothDevices();
    auto matches = [&](auto const& info) {
      return GetDeviceAddressType(info) == type &&
             wpi::util::equals_lower(GetDeviceTarget(info), target) &&
             info.Pairing().IsPaired();
    };
    if (std::ranges::count_if(devices, matches) > 1) {
      return "Multiple Bluetooth devices match. Remove the bond in Windows "
             "settings.";
    }
    for (auto const& info : devices) {
      if (!matches(info)) {
        continue;
      }
      auto status = info.Pairing().UnpairAsync().get().Status();
      if (status != dev::DeviceUnpairingResultStatus::Unpaired &&
          status != dev::DeviceUnpairingResultStatus::AlreadyUnpaired) {
        return std::format(
            "Windows could not forget the Bluetooth device (status {}).",
            static_cast<int>(status));
      }
      return {};
    }
    return {};
  } catch (winrt::hresult_error const& error) {
    return std::format("Windows could not forget the Bluetooth device: {}",
                       ToString(error));
  }
}

bool BluetoothLEPacketClient::Connect(BluetoothLEPacketClientConfig config) {
  config.preferL2CAP = false;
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
