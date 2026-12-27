// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "BlueZInternal.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../cpp/BluetoothAddress.hpp"
#include "DBusRuntime.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/scope"

namespace wpi::net::linuxbluetooth {
namespace {

#define dbus_bus_get_private DBus().dbus_bus_get_private
#define dbus_connection_close DBus().dbus_connection_close
#define dbus_connection_flush DBus().dbus_connection_flush
#define dbus_connection_read_write_dispatch \
  DBus().dbus_connection_read_write_dispatch
#define dbus_connection_register_object_path \
  DBus().dbus_connection_register_object_path
#define dbus_connection_send DBus().dbus_connection_send
#define dbus_connection_send_with_reply DBus().dbus_connection_send_with_reply
#define dbus_connection_send_with_reply_and_block \
  DBus().dbus_connection_send_with_reply_and_block
#define dbus_connection_set_exit_on_disconnect \
  DBus().dbus_connection_set_exit_on_disconnect
#define dbus_connection_unref DBus().dbus_connection_unref
#define dbus_connection_unregister_object_path \
  DBus().dbus_connection_unregister_object_path
#define dbus_message_get_error_name DBus().dbus_message_get_error_name
#define dbus_message_get_interface DBus().dbus_message_get_interface
#define dbus_message_get_member DBus().dbus_message_get_member
#define dbus_message_get_type DBus().dbus_message_get_type
#define dbus_message_iter_append_basic DBus().dbus_message_iter_append_basic
#define dbus_message_iter_close_container \
  DBus().dbus_message_iter_close_container
#define dbus_message_iter_get_arg_type DBus().dbus_message_iter_get_arg_type
#define dbus_message_iter_get_basic DBus().dbus_message_iter_get_basic
#define dbus_message_iter_init DBus().dbus_message_iter_init
#define dbus_message_iter_init_append DBus().dbus_message_iter_init_append
#define dbus_message_iter_next DBus().dbus_message_iter_next
#define dbus_message_iter_open_container DBus().dbus_message_iter_open_container
#define dbus_message_iter_recurse DBus().dbus_message_iter_recurse
#define dbus_message_new_error DBus().dbus_message_new_error
#define dbus_message_new_method_call DBus().dbus_message_new_method_call
#define dbus_message_new_method_return DBus().dbus_message_new_method_return
#define dbus_pending_call_get_completed DBus().dbus_pending_call_get_completed
#define dbus_pending_call_steal_reply DBus().dbus_pending_call_steal_reply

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

constexpr const char* BLUEZ_SERVICE = "org.bluez";
constexpr const char* BLUEZ_ROOT_PATH = "/";
constexpr const char* BLUEZ_MANAGER_PATH = "/org/bluez";
constexpr const char* BLUEZ_ADAPTER_INTERFACE = "org.bluez.Adapter1";
constexpr const char* BLUEZ_DEVICE_INTERFACE = "org.bluez.Device1";
constexpr const char* BLUEZ_AGENT_INTERFACE = "org.bluez.Agent1";
constexpr const char* BLUEZ_AGENT_MANAGER_INTERFACE = "org.bluez.AgentManager1";
constexpr const char* DBUS_OBJECT_MANAGER_INTERFACE =
    "org.freedesktop.DBus.ObjectManager";
constexpr const char* DBUS_PROPERTIES_INTERFACE =
    "org.freedesktop.DBus.Properties";
constexpr const char* DBUS_INTROSPECTABLE_INTERFACE =
    "org.freedesktop.DBus.Introspectable";
constexpr const char* BLUEZ_AGENT_PATH = "/org/wpilib/wpinet/bluetooth/agent";
constexpr const char* BLUEZ_AGENT_CAPABILITY = "NoInputNoOutput";
constexpr std::chrono::milliseconds BLUEZ_PAIR_TIMEOUT{30000};
constexpr std::chrono::milliseconds BLUEZ_DISCONNECT_TIMEOUT{5000};

struct BlueZAdapterInfo {
  std::string path;
  std::string address;
  bool hasPowered = false;
  bool powered = false;
};

struct BlueZObjects {
  std::vector<BlueZAdapterInfo> adapters;
  std::vector<BlueZDeviceInfo> devices;
};

class BlueZClient {
 public:
  ~BlueZClient() {
    UnregisterPairingAgent();
    if (m_connection != nullptr) {
      dbus_connection_close(m_connection);
      dbus_connection_unref(m_connection);
    }
  }

  bool Connect(std::string* error) {
    if (DBusApi::Get(error) == nullptr) {
      return false;
    }

    DBusErrorHolder dbusError;
    m_connection = dbus_bus_get_private(DBUS_BUS_SYSTEM, &dbusError.error);
    if (m_connection == nullptr) {
      *error = dbusError.GetMessage("Failed to connect to the system D-Bus");
      return false;
    }
    dbus_connection_set_exit_on_disconnect(m_connection, false);
    return true;
  }

  bool GetManagedObjects(BlueZObjects* objects, std::string* error) {
    DBusMessagePtr reply =
        CallMethod(BLUEZ_ROOT_PATH, DBUS_OBJECT_MANAGER_INTERFACE,
                   "GetManagedObjects", DBUS_TIMEOUT_USE_DEFAULT, {}, error);
    if (!reply) {
      return false;
    }
    return ParseManagedObjects(reply.Get(), objects, error);
  }

  bool StartDiscovery(const std::string& adapterPath, std::string* error,
                      std::string* errorName) {
    return CallNoArgs(adapterPath.c_str(), BLUEZ_ADAPTER_INTERFACE,
                      "StartDiscovery", DBUS_TIMEOUT_USE_DEFAULT, error,
                      errorName);
  }

  bool SetLEDiscoveryFilter(const std::string& adapterPath, std::string* error,
                            std::string* errorName) {
    // SetDiscoveryFilter takes a dictionary of string keys and variant values.
    // Ask for service data even when successive advertisements are identical.
    return CallMethod(
               adapterPath.c_str(), BLUEZ_ADAPTER_INTERFACE,
               "SetDiscoveryFilter", DBUS_TIMEOUT_USE_DEFAULT,
               [](DBusMessage* message) {
                 DBusMessageIter iter;
                 dbus_message_iter_init_append(message, &iter);

                 DBusMessageIter filter;
                 if (!dbus_message_iter_open_container(&iter, DBUS_TYPE_ARRAY,
                                                       "{sv}", &filter)) {
                   return false;
                 }

                 auto add = [&](const char* key, int type,
                                const char* signature, const void* value) {
                   DBusMessageIter entry, variant;
                   return dbus_message_iter_open_container(
                              &filter, DBUS_TYPE_DICT_ENTRY, nullptr, &entry) &&
                          dbus_message_iter_append_basic(
                              &entry, DBUS_TYPE_STRING, &key) &&
                          dbus_message_iter_open_container(
                              &entry, DBUS_TYPE_VARIANT, signature, &variant) &&
                          dbus_message_iter_append_basic(&variant, type,
                                                         value) &&
                          dbus_message_iter_close_container(&entry, &variant) &&
                          dbus_message_iter_close_container(&filter, &entry);
                 };
                 const char* transport = "le";
                 dbus_bool_t enabled = true;
                 return add("Transport", DBUS_TYPE_STRING, "s", &transport) &&
                        add("DuplicateData", DBUS_TYPE_BOOLEAN, "b",
                            &enabled) &&
                        dbus_message_iter_close_container(&iter, &filter);
               },
               error, errorName)
               .Get() != nullptr;
  }

  // BlueZ keeps the last ServiceData on Device1 even after the advertiser
  // changes modes. Only expose reports received by this private scan.
  void WatchServiceData() {
    for (auto rule : {"type='signal',sender='org.bluez',"
                      "interface='org.freedesktop.DBus.Properties',"
                      "member='PropertiesChanged',arg0='org.bluez.Device1'",
                      "type='signal',sender='org.bluez',"
                      "interface='org.freedesktop.DBus.ObjectManager',"
                      "member='InterfacesAdded'"}) {
      DBusErrorHolder error;
      DBus().dbus_bus_add_match(m_connection, rule, &error.error);
    }
  }

  void CollectServiceData(std::chrono::milliseconds timeout,
                          std::string_view stopOnTarget, std::string targetPath,
                          std::optional<BluetoothAddressType> type) {
    auto end = std::chrono::steady_clock::now() + timeout;
    while (true) {
      auto wait = std::chrono::ceil<std::chrono::milliseconds>(
          end - std::chrono::steady_clock::now());
      if (wait.count() <= 0) {
        break;
      }
      DBusMessagePtr message{DBus().dbus_connection_pop_message(m_connection)};
      if (message) {
        if (ReadAdvertisement(message.Get(), stopOnTarget, &targetPath, type)) {
          // BlueZ can send RSSI and ServiceData in separate signals.
          end = std::min(end, std::chrono::steady_clock::now() +
                                  std::chrono::milliseconds{50});
        }
      } else if (!DBus().dbus_connection_read_write(
                     m_connection, static_cast<int>(wait.count()))) {
        break;
      }
    }
  }

  void StopDiscovery(const std::string& adapterPath) {
    std::string error;
    std::string errorName;
    CallNoArgs(adapterPath.c_str(), BLUEZ_ADAPTER_INTERFACE, "StopDiscovery",
               DBUS_TIMEOUT_USE_DEFAULT, &error, &errorName);
  }

  bool RemoveDevice(const std::string& path, std::string* error) {
    auto adapter = path.substr(0, path.rfind('/'));
    return CallMethod(
               adapter.c_str(), BLUEZ_ADAPTER_INTERFACE, "RemoveDevice",
               DBUS_TIMEOUT_USE_DEFAULT,
               [&](DBusMessage* message) {
                 DBusMessageIter iter;
                 dbus_message_iter_init_append(message, &iter);
                 const char* object = path.c_str();
                 return dbus_message_iter_append_basic(
                     &iter, DBUS_TYPE_OBJECT_PATH, &object);
               },
               error)
               .Get() != nullptr;
  }

  bool PairDevice(const std::string& devicePath, std::string* error,
                  std::string* errorName,
                  const std::function<bool()>& canceled) {
    m_pairingDevicePath = devicePath;
    if (!RegisterPairingAgent(error)) {
      return false;
    }

    DBusMessagePtr request{dbus_message_new_method_call(
        BLUEZ_SERVICE, devicePath.c_str(), BLUEZ_DEVICE_INTERFACE, "Pair")};
    if (!request) {
      *error = "Failed to create Bluetooth pairing request";
      return false;
    }

    DBusPendingCall* pendingCall = nullptr;
    if (!dbus_connection_send_with_reply(
            m_connection, request.Get(), &pendingCall,
            static_cast<int>(BLUEZ_PAIR_TIMEOUT.count())) ||
        pendingCall == nullptr) {
      *error = "Failed to send Bluetooth pairing request";
      return false;
    }
    DBusPendingCallPtr pending{pendingCall};
    dbus_connection_flush(m_connection);

    // BlueZ can call our pairing agent on this same connection before it
    // replies to Pair. Dispatch those calls while waiting for the reply.
    auto deadline = std::chrono::steady_clock::now() + BLUEZ_PAIR_TIMEOUT;
    while (!dbus_pending_call_get_completed(pending.Get())) {
      auto now = std::chrono::steady_clock::now();
      if ((canceled && canceled()) || now >= deadline) {
        std::string cancelError;
        CallNoArgs(devicePath.c_str(), BLUEZ_DEVICE_INTERFACE, "CancelPairing",
                   static_cast<int>(BLUEZ_DISCONNECT_TIMEOUT.count()),
                   &cancelError, nullptr);
        *error = now >= deadline ? "Bluetooth pairing timed out"
                                 : "Bluetooth pairing canceled";
        return false;
      }

      auto remaining =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
      int dispatchTimeout =
          static_cast<int>(std::min<std::chrono::milliseconds>(
                               remaining, std::chrono::milliseconds{100})
                               .count());
      if (!dbus_connection_read_write_dispatch(m_connection, dispatchTimeout)) {
        *error = "D-Bus connection closed during Bluetooth pairing";
        return false;
      }
    }

    DBusMessagePtr reply{dbus_pending_call_steal_reply(pending.Get())};
    if (!reply) {
      *error = "Bluetooth pairing did not return a response";
      return false;
    }
    if (dbus_message_get_type(reply.Get()) == DBUS_MESSAGE_TYPE_ERROR) {
      *errorName = GetMessageErrorName(reply.Get());
      *error = GetMessageError(reply.Get(), "Bluetooth pairing failed");
      return false;
    }
    return true;
  }

  bool SetTrusted(const std::string& devicePath, bool trusted,
                  std::string* error) {
    return CallMethod(
               devicePath.c_str(), DBUS_PROPERTIES_INTERFACE, "Set",
               DBUS_TIMEOUT_USE_DEFAULT,
               [&](DBusMessage* message) {
                 DBusMessageIter iter;
                 dbus_message_iter_init_append(message, &iter);
                 const char* interface = BLUEZ_DEVICE_INTERFACE;
                 const char* property = "Trusted";
                 int trustedValue = trusted ? 1 : 0;
                 if (!dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING,
                                                     &interface) ||
                     !dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING,
                                                     &property)) {
                   return false;
                 }

                 DBusMessageIter variant;
                 if (!dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT,
                                                       "b", &variant)) {
                   return false;
                 }
                 if (!dbus_message_iter_append_basic(
                         &variant, DBUS_TYPE_BOOLEAN, &trustedValue)) {
                   return false;
                 }
                 return dbus_message_iter_close_container(&iter, &variant) != 0;
               },
               error)
               .Get() != nullptr;
  }

  bool DisconnectDevice(const std::string& devicePath, std::string* error,
                        std::string* errorName) {
    return CallNoArgs(devicePath.c_str(), BLUEZ_DEVICE_INTERFACE, "Disconnect",
                      static_cast<int>(BLUEZ_DISCONNECT_TIMEOUT.count()), error,
                      errorName);
  }

 private:
  using AppendArgsFunc = std::function<bool(DBusMessage*)>;

  static DBusHandlerResult AgentMessageHandler(DBusConnection* connection,
                                               DBusMessage* message,
                                               void* userData) {
    return static_cast<BlueZClient*>(userData)->HandleAgentMessage(connection,
                                                                   message);
  }

  bool RegisterPairingAgent(std::string* error) {
    if (m_agentRegistered) {
      return true;
    }

    static DBusObjectPathVTable vtable{
        nullptr, AgentMessageHandler, nullptr, nullptr, nullptr, nullptr};
    if (!dbus_connection_register_object_path(m_connection, BLUEZ_AGENT_PATH,
                                              &vtable, this)) {
      *error = "Failed to register Bluetooth pairing agent object";
      return false;
    }
    m_agentObjectRegistered = true;

    bool registered = CallMethod(
                          BLUEZ_MANAGER_PATH, BLUEZ_AGENT_MANAGER_INTERFACE,
                          "RegisterAgent", DBUS_TIMEOUT_USE_DEFAULT,
                          [&](DBusMessage* message) {
                            DBusMessageIter iter;
                            dbus_message_iter_init_append(message, &iter);
                            const char* path = BLUEZ_AGENT_PATH;
                            const char* capability = BLUEZ_AGENT_CAPABILITY;
                            return dbus_message_iter_append_basic(
                                       &iter, DBUS_TYPE_OBJECT_PATH, &path) &&
                                   dbus_message_iter_append_basic(
                                       &iter, DBUS_TYPE_STRING, &capability);
                          },
                          error)
                          .Get() != nullptr;
    if (!registered) {
      UnregisterPairingAgent();
      return false;
    }
    m_agentRegistered = true;

    // RegisterAgent already scopes this agent to our own Pair() calls.
    return true;
  }

  void UnregisterPairingAgent() {
    if (m_connection == nullptr) {
      return;
    }

    if (m_agentObjectRegistered) {
      dbus_connection_unregister_object_path(m_connection, BLUEZ_AGENT_PATH);
      m_agentObjectRegistered = false;
    }
    m_agentRegistered = false;
  }

  DBusHandlerResult HandleAgentMessage(DBusConnection* connection,
                                       DBusMessage* message) {
    DBusMessagePtr reply;
    auto result = CreateBlueZPairingReply(message, m_pairingDevicePath, &reply);
    if (result != DBUS_HANDLER_RESULT_HANDLED) {
      return result;
    }
    if (!dbus_connection_send(connection, reply.Get(), nullptr)) {
      return DBUS_HANDLER_RESULT_NEED_MEMORY;
    }
    dbus_connection_flush(connection);
    return DBUS_HANDLER_RESULT_HANDLED;
  }

  bool CallNoArgs(const char* path, const char* interface, const char* method,
                  int timeoutMs, std::string* error, std::string* errorName) {
    DBusMessagePtr reply =
        CallMethod(path, interface, method, timeoutMs, {}, error, errorName);
    return static_cast<bool>(reply);
  }

  DBusMessagePtr CallMethod(const char* path, const char* interface,
                            const char* method, int timeoutMs,
                            AppendArgsFunc appendArgs, std::string* error,
                            std::string* errorName = nullptr) {
    if (errorName != nullptr) {
      errorName->clear();
    }

    DBusMessagePtr request{
        dbus_message_new_method_call(BLUEZ_SERVICE, path, interface, method)};
    if (!request) {
      *error = "Failed to create D-Bus method call";
      return {};
    }

    if (appendArgs && !appendArgs(request.Get())) {
      *error = "Failed to append D-Bus method arguments";
      return {};
    }

    DBusErrorHolder dbusError;
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(
        m_connection, request.Get(), timeoutMs, &dbusError.error);
    if (reply == nullptr) {
      if (errorName != nullptr) {
        *errorName = dbusError.GetName();
      }
      *error = dbusError.GetMessage("D-Bus method call failed");
      return {};
    }
    return DBusMessagePtr{reply};
  }

  std::string GetString(DBusMessageIter* iter) {
    const char* value = nullptr;
    dbus_message_iter_get_basic(iter, &value);
    return value != nullptr ? std::string{value} : std::string{};
  }

  bool GetBool(DBusMessageIter* iter) {
    int value = 0;
    dbus_message_iter_get_basic(iter, &value);
    return value != 0;
  }

  bool GetVariantString(DBusMessageIter* iter, std::string* value) {
    if (dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) {
      return false;
    }
    DBusMessageIter variant;
    dbus_message_iter_recurse(iter, &variant);
    int type = dbus_message_iter_get_arg_type(&variant);
    if (type != DBUS_TYPE_STRING && type != DBUS_TYPE_OBJECT_PATH) {
      return false;
    }
    *value = GetString(&variant);
    return true;
  }

  bool GetVariantBool(DBusMessageIter* iter, bool* value) {
    if (dbus_message_iter_get_arg_type(iter) != DBUS_TYPE_VARIANT) {
      return false;
    }
    DBusMessageIter variant;
    dbus_message_iter_recurse(iter, &variant);
    if (dbus_message_iter_get_arg_type(&variant) != DBUS_TYPE_BOOLEAN) {
      return false;
    }
    *value = GetBool(&variant);
    return true;
  }

  void ParseAdapterProperties(const std::string& path, DBusMessageIter* props,
                              BlueZObjects* objects) {
    BlueZAdapterInfo adapter;
    adapter.path = path;

    while (dbus_message_iter_get_arg_type(props) == DBUS_TYPE_DICT_ENTRY) {
      DBusMessageIter entry;
      dbus_message_iter_recurse(props, &entry);
      if (dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_STRING) {
        dbus_message_iter_next(props);
        continue;
      }

      std::string property = GetString(&entry);
      if (!dbus_message_iter_next(&entry)) {
        dbus_message_iter_next(props);
        continue;
      }

      if (property == "Address") {
        GetVariantString(&entry, &adapter.address);
      } else if (property == "Powered") {
        bool powered = false;
        if (GetVariantBool(&entry, &powered)) {
          adapter.hasPowered = true;
          adapter.powered = powered;
        }
      }

      dbus_message_iter_next(props);
    }

    objects->adapters.emplace_back(std::move(adapter));
  }

  // Find a value in a string-keyed D-Bus dictionary, unwrapping variants.
  bool Lookup(DBusMessageIter* array, std::string_view key,
              DBusMessageIter* value) {
    if (dbus_message_iter_get_arg_type(array) != DBUS_TYPE_ARRAY) {
      return false;
    }
    DBusMessageIter entries;
    dbus_message_iter_recurse(array, &entries);
    while (dbus_message_iter_get_arg_type(&entries) == DBUS_TYPE_DICT_ENTRY) {
      DBusMessageIter pair;
      dbus_message_iter_recurse(&entries, &pair);
      if (dbus_message_iter_get_arg_type(&pair) == DBUS_TYPE_STRING &&
          GetString(&pair) == key && dbus_message_iter_next(&pair)) {
        if (dbus_message_iter_get_arg_type(&pair) == DBUS_TYPE_VARIANT) {
          dbus_message_iter_recurse(&pair, value);
        } else {
          *value = pair;
        }
        return true;
      }
      dbus_message_iter_next(&entries);
    }
    return false;
  }

  bool ReadAdvertisement(DBusMessage* message, std::string_view stopOnTarget,
                         std::string* targetPath,
                         std::optional<BluetoothAddressType> type) {
    DBusMessageIter iter, props, data;
    auto member = dbus_message_get_member(message);
    if (!member || !dbus_message_iter_init(message, &iter)) {
      return false;
    }
    std::string path;
    if (std::strcmp(member, "InterfacesAdded") == 0 &&
        dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_OBJECT_PATH) {
      path = GetString(&iter);
      if (!dbus_message_iter_next(&iter) ||
          !Lookup(&iter, BLUEZ_DEVICE_INTERFACE, &props)) {
        return false;
      }
    } else if (std::strcmp(member, "PropertiesChanged") == 0) {
      auto object = DBus().dbus_message_get_path(message);
      if (!object || !dbus_message_iter_next(&iter)) {
        return false;
      }
      path = object;
      props = iter;
    } else {
      return false;
    }
    // New devices include their address in InterfacesAdded. For known
    // devices, PropertiesChanged only identifies the device by object path.
    DBusMessageIter address, addressType;
    if (!stopOnTarget.empty() && path != *targetPath &&
        Lookup(&props, "Address", &address) &&
        dbus_message_iter_get_arg_type(&address) == DBUS_TYPE_STRING &&
        wpi::util::equals_lower(GetString(&address), stopOnTarget) &&
        (!type ||
         (Lookup(&props, "AddressType", &addressType) &&
          dbus_message_iter_get_arg_type(&addressType) == DBUS_TYPE_STRING &&
          GetString(&addressType) ==
              (*type == BluetoothAddressType::PUBLIC ? "public" : "random")))) {
      *targetPath = path;
    }
    bool match = !targetPath->empty() && path == *targetPath;
    if (!Lookup(&props, "ServiceData", &data) ||
        dbus_message_iter_get_arg_type(&data) != DBUS_TYPE_ARRAY) {
      // An idle device can advertise without any service data.
      if (!Lookup(&props, "RSSI", &data)) {
        return false;
      }
      // Distinguish a live report without service data from a cached Device1.
      // An RSSI-only update must not erase service data from this scan.
      m_scanData.try_emplace(path);
      return match;
    }
    auto& services = m_scanData[path];
    services.clear();
    DBusMessageIter entries;
    dbus_message_iter_recurse(&data, &entries);
    while (dbus_message_iter_get_arg_type(&entries) == DBUS_TYPE_DICT_ENTRY) {
      DBusMessageIter pair, array, bytes;
      dbus_message_iter_recurse(&entries, &pair);
      if (dbus_message_iter_get_arg_type(&pair) != DBUS_TYPE_STRING) {
        break;
      }
      auto uuid = GetString(&pair);
      if (!dbus_message_iter_next(&pair) ||
          dbus_message_iter_get_arg_type(&pair) != DBUS_TYPE_VARIANT) {
        break;
      }
      dbus_message_iter_recurse(&pair, &array);
      if (dbus_message_iter_get_arg_type(&array) != DBUS_TYPE_ARRAY) {
        break;
      }
      dbus_message_iter_recurse(&array, &bytes);
      auto& payload = services[uuid];
      while (dbus_message_iter_get_arg_type(&bytes) == DBUS_TYPE_BYTE) {
        uint8_t byte = 0;
        dbus_message_iter_get_basic(&bytes, &byte);
        payload.push_back(byte);
        dbus_message_iter_next(&bytes);
      }
      dbus_message_iter_next(&entries);
    }
    return match;
  }

  void ParseDeviceProperties(const std::string& path, DBusMessageIter* props,
                             BlueZObjects* objects) {
    BlueZDeviceInfo deviceInfo;
    deviceInfo.path = path;
    if (auto it = m_scanData.find(path); it != m_scanData.end()) {
      deviceInfo.device.advertisementReceived = true;
      deviceInfo.device.serviceData = std::move(it->second);
    }
    bool typed = false;

    std::string alias;
    while (dbus_message_iter_get_arg_type(props) == DBUS_TYPE_DICT_ENTRY) {
      DBusMessageIter entry;
      dbus_message_iter_recurse(props, &entry);
      if (dbus_message_iter_get_arg_type(&entry) != DBUS_TYPE_STRING) {
        dbus_message_iter_next(props);
        continue;
      }

      std::string property = GetString(&entry);
      if (!dbus_message_iter_next(&entry)) {
        dbus_message_iter_next(props);
        continue;
      }

      if (property == "Address") {
        GetVariantString(&entry, &deviceInfo.device.target);
      } else if (property == "Name") {
        GetVariantString(&entry, &deviceInfo.device.name);
      } else if (property == "Alias") {
        GetVariantString(&entry, &alias);
      } else if (property == "AddressType") {
        std::string addressType;
        typed = GetVariantString(&entry, &addressType) &&
                (addressType == "public" || addressType == "random");
        if (addressType == "public") {
          deviceInfo.device.addressType = BluetoothAddressType::PUBLIC;
        }
      } else if (property == "Adapter") {
        GetVariantString(&entry, &deviceInfo.adapter);
      } else if (property == "Bonded") {
        GetVariantBool(&entry, &deviceInfo.bonded);
      } else if (property == "Connected") {
        GetVariantBool(&entry, &deviceInfo.connected);
      } else if (property == "Paired") {
        GetVariantBool(&entry, &deviceInfo.device.paired);
      }

      dbus_message_iter_next(props);
    }

    if (deviceInfo.device.name.empty()) {
      deviceInfo.device.name = std::move(alias);
    }
    deviceInfo.device.pairable = !deviceInfo.device.paired;
    if (typed && detail::ParseBluetoothAddress(deviceInfo.device.target)) {
      objects->devices.emplace_back(std::move(deviceInfo));
    }
  }

  bool ParseManagedObjects(DBusMessage* message, BlueZObjects* objects,
                           std::string* error) {
    // GetManagedObjects returns three nested dictionaries (a{oa{sa{sv}}}).
    // Each object path maps to interfaces, and each interface maps property
    // names to variant values.
    objects->adapters.clear();
    objects->devices.clear();

    DBusMessageIter iter;
    if (!dbus_message_iter_init(message, &iter) ||
        dbus_message_iter_get_arg_type(&iter) != DBUS_TYPE_ARRAY) {
      *error = "BlueZ returned an invalid managed object list";
      return false;
    }

    DBusMessageIter objectArray;
    dbus_message_iter_recurse(&iter, &objectArray);
    while (dbus_message_iter_get_arg_type(&objectArray) ==
           DBUS_TYPE_DICT_ENTRY) {
      DBusMessageIter objectEntry;
      dbus_message_iter_recurse(&objectArray, &objectEntry);
      if (dbus_message_iter_get_arg_type(&objectEntry) !=
          DBUS_TYPE_OBJECT_PATH) {
        dbus_message_iter_next(&objectArray);
        continue;
      }
      std::string objectPath = GetString(&objectEntry);
      if (!dbus_message_iter_next(&objectEntry) ||
          dbus_message_iter_get_arg_type(&objectEntry) != DBUS_TYPE_ARRAY) {
        dbus_message_iter_next(&objectArray);
        continue;
      }

      DBusMessageIter interfaces;
      dbus_message_iter_recurse(&objectEntry, &interfaces);
      while (dbus_message_iter_get_arg_type(&interfaces) ==
             DBUS_TYPE_DICT_ENTRY) {
        DBusMessageIter interfaceEntry;
        dbus_message_iter_recurse(&interfaces, &interfaceEntry);
        if (dbus_message_iter_get_arg_type(&interfaceEntry) !=
            DBUS_TYPE_STRING) {
          dbus_message_iter_next(&interfaces);
          continue;
        }
        std::string interfaceName = GetString(&interfaceEntry);
        if (!dbus_message_iter_next(&interfaceEntry) ||
            dbus_message_iter_get_arg_type(&interfaceEntry) !=
                DBUS_TYPE_ARRAY) {
          dbus_message_iter_next(&interfaces);
          continue;
        }

        DBusMessageIter properties;
        dbus_message_iter_recurse(&interfaceEntry, &properties);
        if (interfaceName == BLUEZ_ADAPTER_INTERFACE) {
          ParseAdapterProperties(objectPath, &properties, objects);
        } else if (interfaceName == BLUEZ_DEVICE_INTERFACE) {
          ParseDeviceProperties(objectPath, &properties, objects);
        }

        dbus_message_iter_next(&interfaces);
      }

      dbus_message_iter_next(&objectArray);
    }
    return true;
  }

  std::string GetMessageErrorName(DBusMessage* message) {
    const char* name = dbus_message_get_error_name(message);
    return name != nullptr ? std::string{name} : std::string{};
  }

  std::string GetMessageError(DBusMessage* message, std::string_view fallback) {
    std::string error = GetMessageErrorName(message);
    if (error.empty()) {
      error = std::string{fallback};
    }

    DBusMessageIter iter;
    if (dbus_message_iter_init(message, &iter) &&
        dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_STRING) {
      std::string detail = GetString(&iter);
      if (!detail.empty()) {
        return std::format("{}: {}", error, detail);
      }
    }
    return error;
  }

  DBusConnection* m_connection = nullptr;
  bool m_agentObjectRegistered = false;
  bool m_agentRegistered = false;
  std::map<std::string, decltype(BluetoothLEDeviceInfo::serviceData)>
      m_scanData;
  std::string m_pairingDevicePath;
};

const BlueZAdapterInfo* SelectBluetoothAdapter(
    const std::vector<BlueZAdapterInfo>& adapters) {
  auto powered =
      std::find_if(adapters.begin(), adapters.end(), [](const auto& adapter) {
        return !adapter.hasPowered || adapter.powered;
      });
  if (powered != adapters.end()) {
    return &*powered;
  }
  return adapters.empty() ? nullptr : &adapters.front();
}

}  // namespace

const BlueZDeviceInfo* FindBluetoothDevice(
    const std::vector<BlueZDeviceInfo>& devices, std::string_view target,
    std::optional<BluetoothAddressType> type) {
  const BlueZDeviceInfo* found = nullptr;
  for (auto& info : devices) {
    if ((!type || info.device.addressType == *type) &&
        (wpi::util::equals_lower(info.device.target, target) ||
         info.path == target)) {
      if (found) {
        return nullptr;
      }
      found = &info;
    }
  }
  return found;
}

DBusHandlerResult CreateBlueZPairingReply(DBusMessage* message,
                                          std::string_view devicePath,
                                          DBusMessagePtr* reply) {
  const char* interface = dbus_message_get_interface(message);
  const char* member = dbus_message_get_member(message);
  if (member == nullptr) {
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
  }

  if (interface != nullptr &&
      std::strcmp(interface, DBUS_INTROSPECTABLE_INTERFACE) == 0 &&
      std::strcmp(member, "Introspect") == 0) {
    *reply = DBusMessagePtr{dbus_message_new_method_return(message)};
    if (!*reply) {
      return DBUS_HANDLER_RESULT_NEED_MEMORY;
    }
    DBusMessageIter iter;
    dbus_message_iter_init_append(reply->Get(), &iter);
    const char* xml =
        "<node><interface name=\"org.bluez.Agent1\">"
        "<method name=\"Release\"/>"
        "<method name=\"RequestConfirmation\"/>"
        "<method name=\"RequestAuthorization\"/>"
        "<method name=\"AuthorizeService\"/>"
        "<method name=\"Cancel\"/>"
        "</interface></node>";
    if (!dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &xml)) {
      return DBUS_HANDLER_RESULT_NEED_MEMORY;
    }
  } else if (interface == nullptr ||
             std::strcmp(interface, BLUEZ_AGENT_INTERFACE) != 0) {
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
  } else if (std::strcmp(member, "RequestPinCode") == 0 ||
             std::strcmp(member, "RequestPasskey") == 0) {
    *reply = DBusMessagePtr{dbus_message_new_error(
        message, "org.bluez.Error.Rejected", "Pairing requires user input")};
  } else if (std::strcmp(member, "Release") == 0 ||
             std::strcmp(member, "Cancel") == 0) {
    *reply = DBusMessagePtr{dbus_message_new_method_return(message)};
  } else if (std::strcmp(member, "DisplayPinCode") == 0 ||
             std::strcmp(member, "DisplayPasskey") == 0 ||
             std::strcmp(member, "RequestConfirmation") == 0 ||
             std::strcmp(member, "RequestAuthorization") == 0 ||
             std::strcmp(member, "AuthorizeService") == 0) {
    DBusMessageIter iter;
    const char* requestedDevice = nullptr;
    if (dbus_message_iter_init(message, &iter) &&
        dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_OBJECT_PATH) {
      dbus_message_iter_get_basic(&iter, &requestedDevice);
    }
    if (requestedDevice != nullptr && !devicePath.empty() &&
        devicePath == requestedDevice) {
      *reply = DBusMessagePtr{dbus_message_new_method_return(message)};
    } else {
      *reply = DBusMessagePtr{dbus_message_new_error(
          message, "org.bluez.Error.Rejected", "Unexpected pairing device")};
    }
  } else {
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
  }

  if (!*reply) {
    return DBUS_HANDLER_RESULT_NEED_MEMORY;
  }
  return DBUS_HANDLER_RESULT_HANDLED;
}

BluetoothLEDeviceScanResult ScanBlueZDevices(
    std::chrono::milliseconds timeout, std::string_view stopOnTarget,
    std::optional<BluetoothAddressType> type) {
  BluetoothLEDeviceScanResult result;
  result.supported = true;

  BlueZClient bluez;
  if (!bluez.Connect(&result.error)) {
    return result;
  }

  BlueZObjects objects;
  if (!bluez.GetManagedObjects(&objects, &result.error)) {
    return result;
  }

  const BlueZAdapterInfo* adapter = SelectBluetoothAdapter(objects.adapters);
  if (adapter == nullptr) {
    result.error = "No BlueZ Bluetooth adapter was found";
    return result;
  }

  if (timeout > std::chrono::milliseconds{0}) {
    if (adapter->hasPowered && !adapter->powered) {
      result.error = "Bluetooth adapter is powered off";
      return result;
    }

    std::string discoveryError;
    std::string discoveryErrorName;
    if (!bluez.SetLEDiscoveryFilter(adapter->path, &discoveryError,
                                    &discoveryErrorName)) {
      result.error = std::move(discoveryError);
      return result;
    }

    bluez.WatchServiceData();
    bool discoveryStarted = bluez.StartDiscovery(adapter->path, &discoveryError,
                                                 &discoveryErrorName);
    if (!discoveryStarted &&
        discoveryErrorName != "org.bluez.Error.InProgress") {
      result.error = std::move(discoveryError);
      return result;
    }

    // BlueZ can remove non-connectable advertisers as soon as discovery
    // stops. Snapshot them first. GetManagedObjects replaces the adapters.
    wpi::util::scope_exit stopDiscovery{
        [&bluez, path = adapter->path] { bluez.StopDiscovery(path); }};
    auto* known =
        stopOnTarget.empty()
            ? nullptr
            : FindBluetoothDevice(objects.devices, stopOnTarget, type);
    bluez.CollectServiceData(timeout, stopOnTarget, known ? known->path : "",
                             type);
    if (!bluez.GetManagedObjects(&objects, &result.error)) {
      return result;
    }
  }

  result.devices.reserve(objects.devices.size());
  for (auto& device : objects.devices) {
    result.devices.emplace_back(std::move(device.device));
  }
  SortBluetoothDevices(&result.devices);
  result.status =
      std::format("Discovered {} Bluetooth LE devices", result.devices.size());
  return result;
}

BluetoothLEPairingResult PairBlueZDevice(
    std::string_view target, bool markTrusted,
    const std::function<bool()>& canceled,
    const std::function<void()>& pairingStarted,
    std::optional<BluetoothAddressType> type, BluetoothLEDeviceInfo* identity,
    std::string* adapterAddress) {
  BluetoothLEPairingResult result;
  result.supported = true;

  if (!detail::ParseBluetoothAddress(target)) {
    result.error = "Linux pairing requires a Bluetooth address";
    return result;
  }

  BlueZClient bluez;
  if (!bluez.Connect(&result.error)) {
    return result;
  }

  BlueZObjects objects;
  if (!bluez.GetManagedObjects(&objects, &result.error)) {
    return result;
  }

  const BlueZDeviceInfo* device =
      FindBluetoothDevice(objects.devices, target, type);
  if (!device && !(canceled && canceled())) {
    // A headless caller can supply an address before BlueZ has discovered it.
    auto scan = ScanBlueZDevices(std::chrono::seconds{2});
    if (!scan.error.empty()) {
      result.error = std::move(scan.error);
      return result;
    }
    if (!bluez.GetManagedObjects(&objects, &result.error)) {
      return result;
    }
    device = FindBluetoothDevice(objects.devices, target, type);
  }
  if (canceled && canceled()) {
    result.error = "Bluetooth pairing canceled";
    return result;
  }
  if (device == nullptr) {
    result.error = "Bluetooth device was not found during discovery";
    return result;
  }

  bool alreadyPaired = device->device.paired;
  auto path = device->path;
  auto adapter = device->adapter;
  if (!alreadyPaired) {
    if (pairingStarted) {
      pairingStarted();
    }
    std::string pairError;
    std::string pairErrorName;
    if (!bluez.PairDevice(device->path, &pairError, &pairErrorName, canceled) &&
        pairErrorName != "org.bluez.Error.AlreadyExists") {
      result.error = std::move(pairError);
      return result;
    }
  }

  if (!bluez.GetManagedObjects(&objects, &result.error)) {
    return result;
  }
  // BlueZ may replace a private address with the identity address on
  // the same device object after pairing. Never switch object or adapter.
  auto refreshed =
      std::ranges::find(objects.devices, path, &BlueZDeviceInfo::path);
  if (refreshed == objects.devices.end() || refreshed->adapter != adapter ||
      !refreshed->device.paired || !refreshed->bonded) {
    result.error =
        "Bluetooth bond or identity could not be verified after pairing";
    return result;
  }
  device = &*refreshed;
  if (identity) {
    *identity = device->device;
  }
  if (adapterAddress) {
    auto local =
        std::ranges::find(objects.adapters, adapter, &BlueZAdapterInfo::path);
    if (local == objects.adapters.end() ||
        !detail::ParseBluetoothAddress(local->address)) {
      result.error = "Cannot verify paired Bluetooth adapter";
      return result;
    }
    *adapterAddress = local->address;
  }
  if (canceled && canceled()) {
    result.error = "Bluetooth pairing canceled";
    return result;
  }
  if (markTrusted && !bluez.SetTrusted(device->path, true, &result.error)) {
    return result;
  }

  result.paired = true;
  result.status = alreadyPaired ? "Bluetooth device is already paired"
                                : "Bluetooth device paired";
  return result;
}

bool HasBlueZBond(std::string_view target, BluetoothAddressType type,
                  std::string_view adapterAddress) {
  BlueZClient bluez;
  BlueZObjects objects;
  std::string error;
  if (!bluez.Connect(&error) || !bluez.GetManagedObjects(&objects, &error)) {
    return false;
  }
  auto peer = FindBluetoothDevice(objects.devices, target, type);
  if (!peer || !peer->connected || !peer->bonded || !peer->device.paired) {
    return false;
  }
  auto adapter = std::ranges::find(objects.adapters, peer->adapter,
                                   &BlueZAdapterInfo::path);
  return adapter != objects.adapters.end() &&
         wpi::util::equals_lower(adapter->address, adapterAddress);
}

std::string UnpairBlueZDevice(std::string_view target,
                              BluetoothAddressType type) {
  if (!detail::ParseBluetoothAddress(target)) {
    return "Select the XRP by Bluetooth address to forget its bond.";
  }
  BlueZClient bluez;
  BlueZObjects objects;
  std::string error;
  if (!bluez.Connect(&error) || !bluez.GetManagedObjects(&objects, &error)) {
    return error;
  }
  const BlueZDeviceInfo* paired = nullptr;
  for (auto& device : objects.devices) {
    if (device.device.paired && device.device.addressType == type &&
        wpi::util::equals_lower(device.device.target, target)) {
      if (paired) {
        return "This XRP is paired on multiple adapters. Remove it in "
               "Bluetooth settings.";
      }
      paired = &device;
    }
  }
  if (paired) {
    bluez.RemoveDevice(paired->path, &error);
  }
  return error;
}

bool DisconnectBlueZDevice(std::string_view target, BluetoothAddressType type,
                           std::string* error) {
  error->clear();
  if (!detail::ParseBluetoothAddress(target)) {
    return true;
  }

  BlueZClient bluez;
  if (!bluez.Connect(error)) {
    return false;
  }

  BlueZObjects objects;
  if (!bluez.GetManagedObjects(&objects, error)) {
    return false;
  }

  const BlueZDeviceInfo* device =
      FindBluetoothDevice(objects.devices, target, type);
  if (device == nullptr) {
    return true;
  }

  std::string disconnectError;
  std::string disconnectErrorName;
  if (!bluez.DisconnectDevice(device->path, &disconnectError,
                              &disconnectErrorName)) {
    if (disconnectErrorName == "org.bluez.Error.NotConnected") {
      return true;
    }
    *error = std::move(disconnectError);
    return false;
  }

  return true;
}

}  // namespace wpi::net::linuxbluetooth
