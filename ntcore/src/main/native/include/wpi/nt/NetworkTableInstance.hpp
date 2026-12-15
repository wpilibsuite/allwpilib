// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "wpi/nt/NetworkTable.hpp"
#include "wpi/nt/NetworkTableEntry.hpp"
#include "wpi/nt/ntcore_c.h"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/protobuf/Protobuf.hpp"
#include "wpi/util/struct/Struct.hpp"

namespace wpi::nt {

class BooleanArrayTopic;
class BooleanTopic;
class DoubleArrayTopic;
class DoubleTopic;
class FloatArrayTopic;
class FloatTopic;
class IntegerArrayTopic;
class IntegerTopic;
class MultiSubscriber;
template <wpi::util::ProtobufSerializable T>
class ProtobufTopic;
class RawTopic;
class StringArrayTopic;
class StringTopic;
template <typename T, typename... I>
  requires wpi::util::StructSerializable<T, I...>
class StructArrayTopic;
template <typename T, typename... I>
  requires wpi::util::StructSerializable<T, I...>
class StructTopic;
class Subscriber;
class Topic;

/**
 * NetworkTables Instance.
 *
 * Instances are completely independent from each other.  Table operations on
 * one instance will not be visible to other instances unless the instances are
 * connected via the network.  The main limitation on instances is that you
 * cannot have two servers on the same network port.  The main utility of
 * instances is for unit testing, but they can also enable one program to
 * connect to two different NetworkTables networks.
 *
 * The global "default" instance (as returned by GetDefault()) is
 * always available, and is intended for the common case when there is only
 * a single NetworkTables instance being used in the program.  The
 * default instance cannot be destroyed.
 *
 * Additional instances can be created with the Create() function.
 * Instances are not reference counted or RAII.  Instead, they must be
 * explicitly destroyed (with Destroy()).
 *
 * @ingroup ntcore_cpp_api
 */
class NetworkTableInstance final {
 public:
  /**
   * Client/server mode flag values (as returned by GetNetworkMode()).
   * This is a bitmask.
   */
  enum class NetworkMode {
    NONE = NT_NET_MODE_NONE,
    SERVER = NT_NET_MODE_SERVER,
    CLIENT = NT_NET_MODE_CLIENT,
    LOCAL = NT_NET_MODE_LOCAL
  };

  /**
   * Logging levels (as used by SetLogger()).
   */
  enum class LogLevel {
    LEVEL_CRITICAL = NT_LOG_CRITICAL,
    LEVEL_ERROR = NT_LOG_ERROR,
    LEVEL_WARNING = NT_LOG_WARNING,
    LEVEL_INFO = NT_LOG_INFO,
    LEVEL_DEBUG = NT_LOG_DEBUG,
    LEVEL_DEBUG_1 = NT_LOG_DEBUG1,
    LEVEL_DEBUG_2 = NT_LOG_DEBUG2,
    LEVEL_DEBUG_3 = NT_LOG_DEBUG3,
    LEVEL_DEBUG_4 = NT_LOG_DEBUG4
  };

  /**
   * The default port that network tables operates on.
   */
  static constexpr unsigned int DEFAULT_PORT = NT_DEFAULT_PORT;

  /**
   * Construct invalid instance.
   */
  NetworkTableInstance() noexcept = default;

  /**
   * Construct from native handle.
   *
   * @param handle Native handle
   */
  explicit NetworkTableInstance(NT_Inst handle) noexcept : m_handle{handle} {}

  /**
   * Determines if the native handle is valid.
   *
   * @return True if the native handle is valid, false otherwise.
   */
  explicit operator bool() const { return m_handle != 0; }

  /**
   * Get global default instance.
   *
   * @return Global default instance
   */
  static NetworkTableInstance GetDefault() {
    return NetworkTableInstance{GetDefaultInstance()};
  }

  /**
   * Create an instance.
   *
   * @return Newly created instance
   */
  static NetworkTableInstance Create() {
    return NetworkTableInstance{CreateInstance()};
  }

  /**
   * Destroys an instance (note: this has global effect).
   * The default instance cannot be destroyed.
   * This should not be called from a listener callback.
   * The behavior of concurrent calls of this function on the same instance is
   * undefined.
   *
   * @param inst Instance
   */
  static void Destroy(NetworkTableInstance& inst) {
    if (inst.m_handle != 0) {
      DestroyInstance(inst.m_handle);
      inst.m_handle = 0;
    }
  }

  /**
   * Gets the native handle for the entry.
   *
   * @return Native handle
   */
  NT_Inst GetHandle() const { return m_handle; }

  /**
   * Gets a "generic" (untyped) topic.
   *
   * @param name topic name
   * @return Topic
   */
  Topic GetTopic(std::string_view name) const;

  /**
   * Gets a boolean topic.
   *
   * @param name topic name
   * @return Topic
   */
  BooleanTopic GetBooleanTopic(std::string_view name) const;

  /**
   * Gets an integer topic.
   *
   * @param name topic name
   * @return Topic
   */
  IntegerTopic GetIntegerTopic(std::string_view name) const;

  /**
   * Gets a float topic.
   *
   * @param name topic name
   * @return Topic
   */
  FloatTopic GetFloatTopic(std::string_view name) const;

  /**
   * Gets a double topic.
   *
   * @param name topic name
   * @return Topic
   */
  DoubleTopic GetDoubleTopic(std::string_view name) const;

  /**
   * Gets a string topic.
   *
   * @param name topic name
   * @return Topic
   */
  StringTopic GetStringTopic(std::string_view name) const;

  /**
   * Gets a raw topic.
   *
   * @param name topic name
   * @return Topic
   */
  RawTopic GetRawTopic(std::string_view name) const;

  /**
   * Gets a boolean array topic.
   *
   * @param name topic name
   * @return Topic
   */
  BooleanArrayTopic GetBooleanArrayTopic(std::string_view name) const;

  /**
   * Gets an integer array topic.
   *
   * @param name topic name
   * @return Topic
   */
  IntegerArrayTopic GetIntegerArrayTopic(std::string_view name) const;

  /**
   * Gets a float array topic.
   *
   * @param name topic name
   * @return Topic
   */
  FloatArrayTopic GetFloatArrayTopic(std::string_view name) const;

  /**
   * Gets a double array topic.
   *
   * @param name topic name
   * @return Topic
   */
  DoubleArrayTopic GetDoubleArrayTopic(std::string_view name) const;

  /**
   * Gets a string array topic.
   *
   * @param name topic name
   * @return Topic
   */
  StringArrayTopic GetStringArrayTopic(std::string_view name) const;

  /**
   * Gets a protobuf serialized value topic.
   *
   * @param name topic name
   * @return Topic
   */
  template <wpi::util::ProtobufSerializable T>
  ProtobufTopic<T> GetProtobufTopic(std::string_view name) const {
    return ProtobufTopic<T>{GetTopic(name)};
  }

  /**
   * Gets a raw struct serialized value topic.
   *
   * @param name topic name
   * @param info optional struct type info
   * @return Topic
   */
  template <typename T, typename... I>
    requires wpi::util::StructSerializable<T, I...>
  StructTopic<T, I...> GetStructTopic(std::string_view name, I... info) const {
    return StructTopic<T, I...>{GetTopic(name), std::move(info)...};
  }

  /**
   * Gets a raw struct serialized array topic.
   *
   * @param name topic name
   * @param info optional struct type info
   * @return Topic
   */
  template <typename T, typename... I>
    requires wpi::util::StructSerializable<T, I...>
  StructArrayTopic<T, I...> GetStructArrayTopic(std::string_view name,
                                                I... info) const {
    return StructArrayTopic<T, I...>{GetTopic(name), std::move(info)...};
  }

  /**
   * Get Published Topics.
   *
   * Returns an array of topics.
   *
   * @return Array of topics.
   */
  std::vector<Topic> GetTopics() {
    auto handles = ::wpi::nt::GetTopics(m_handle, "", 0);
    return {handles.begin(), handles.end()};
  }

  /**
   * Get Published Topics.
   *
   * Returns an array of topics.  The results are filtered by
   * string prefix to only return a subset of all topics.
   *
   * @param prefix  name required prefix; only topics whose name
   *                starts with this string are returned
   * @return Array of topics.
   */
  std::vector<Topic> GetTopics(std::string_view prefix) {
    auto handles = ::wpi::nt::GetTopics(m_handle, prefix, 0);
    return {handles.begin(), handles.end()};
  }

  /**
   * Get Published Topics.
   *
   * Returns an array of topics.  The results are filtered by
   * string prefix and type to only return a subset of all topics.
   *
   * @param prefix  name required prefix; only topics whose name
   *                starts with this string are returned
   * @param types   bitmask of NT_Type values; 0 is treated specially
   *                as a "don't care"
   * @return Array of topics.
   */
  std::vector<Topic> GetTopics(std::string_view prefix, unsigned int types) {
    auto handles = ::wpi::nt::GetTopics(m_handle, prefix, types);
    return {handles.begin(), handles.end()};
  }

  /**
   * Get Published Topics.
   *
   * Returns an array of topics.  The results are filtered by
   * string prefix and type to only return a subset of all topics.
   *
   * @param prefix  name required prefix; only topics whose name
   *                starts with this string are returned
   * @param types   array of type strings
   * @return Array of topic handles.
   */
  std::vector<Topic> GetTopics(std::string_view prefix,
                               std::span<std::string_view> types) {
    auto handles = ::wpi::nt::GetTopics(m_handle, prefix, types);
    return {handles.begin(), handles.end()};
  }

  /**
   * Get Topic Information about multiple topics.
   *
   * Returns an array of topic information (handle, name, type, and properties).
   *
   * @return Array of topic information.
   */
  std::vector<TopicInfo> GetTopicInfo() {
    return ::wpi::nt::GetTopicInfo(m_handle, "", 0);
  }

  /**
   * Get Topic Information about multiple topics.
   *
   * Returns an array of topic information (handle, name, type, and properties).
   * The results are filtered by string prefix to only
   * return a subset of all topics.
   *
   * @param prefix  name required prefix; only topics whose name
   *                starts with this string are returned
   * @return Array of topic information.
   */
  std::vector<TopicInfo> GetTopicInfo(std::string_view prefix) {
    return ::wpi::nt::GetTopicInfo(m_handle, prefix, 0);
  }

  /**
   * Get Topic Information about multiple topics.
   *
   * Returns an array of topic information (handle, name, type, and properties).
   * The results are filtered by string prefix and type to only
   * return a subset of all topics.
   *
   * @param prefix  name required prefix; only topics whose name
   *                starts with this string are returned
   * @param types   bitmask of NT_Type values; 0 is treated specially
   *                as a "don't care"
   * @return Array of topic information.
   */
  std::vector<TopicInfo> GetTopicInfo(std::string_view prefix,
                                      unsigned int types) {
    return ::wpi::nt::GetTopicInfo(m_handle, prefix, types);
  }

  /**
   * Get Topic Information about multiple topics.
   *
   * Returns an array of topic information (handle, name, type, and properties).
   * The results are filtered by string prefix and type to only
   * return a subset of all topics.
   *
   * @param prefix  name required prefix; only topics whose name
   *                starts with this string are returned
   * @param types   array of type strings
   * @return Array of topic information.
   */
  std::vector<TopicInfo> GetTopicInfo(std::string_view prefix,
                                      std::span<std::string_view> types) {
    return ::wpi::nt::GetTopicInfo(m_handle, prefix, types);
  }

  /**
   * Gets the entry for a key.
   *
   * @param name Key
   * @return Network table entry.
   */
  NetworkTableEntry GetEntry(std::string_view name) {
    return NetworkTableEntry{::wpi::nt::GetEntry(m_handle, name)};
  }

  /**
   * Gets the table with the specified key.
   *
   * @param key the key name
   * @return The network table
   */
  std::shared_ptr<NetworkTable> GetTable(std::string_view key) const;

  /**
   * @{
   * @name Listener Functions
   */

  /**
   * Remove a listener.
   *
   * @param listener Listener handle to remove
   */
  static void RemoveListener(NT_Listener listener) {
    ::wpi::nt::RemoveListener(listener);
  }

  /**
   * Wait for the listener queue to be empty. This is primarily
   * useful for deterministic testing. This blocks until either the
   * listener queue is empty (e.g. there are no more events that need to be
   * passed along to callbacks or poll queues) or the timeout expires.
   *
   * @param timeout timeout, in seconds. Set to 0 for non-blocking behavior, or
   *                a negative value to block indefinitely
   * @return False if timed out, otherwise true.
   */
  bool WaitForListenerQueue(double timeout) {
    return ::wpi::nt::WaitForListenerQueue(m_handle, timeout);
  }

  /**
   * Add a connection listener. The callback function is called asynchronously
   * on a separate thread, so it's important to use synchronization or atomics
   * when accessing any shared state from the callback function.
   *
   * @param immediate_notify  notify listener of all existing connections
   * @param callback          listener to add
   * @return Listener handle
   */
  NT_Listener AddConnectionListener(bool immediate_notify,
                                    ListenerCallback callback) const {
    return ::wpi::nt::AddListener(
        m_handle,
        NT_EVENT_CONNECTION | (immediate_notify ? NT_EVENT_IMMEDIATE : 0),
        std::move(callback));
  }

  /**
   * Add a time synchronization listener. The callback function is called
   * asynchronously on a separate thread, so it's important to use
   * synchronization or atomics when accessing any shared state from the
   * callback function.
   *
   * @param immediate_notify  notify listener of current time synchronization
   *                          value
   * @param callback          listener to add
   * @return Listener handle
   */
  NT_Listener AddTimeSyncListener(bool immediate_notify,
                                  ListenerCallback callback) const {
    return ::wpi::nt::AddListener(
        m_handle,
        NT_EVENT_TIME_SYNC | (immediate_notify ? NT_EVENT_IMMEDIATE : 0),
        std::move(callback));
  }

  /**
   * Add a listener for changes on a particular topic. The callback
   * function is called asynchronously on a separate thread, so it's important
   * to use synchronization or atomics when accessing any shared state from the
   * callback function.
   *
   * This creates a corresponding internal subscriber with the lifetime of the
   * listener.
   *
   * @param topic Topic
   * @param eventMask Bitmask of EventFlags values
   * @param listener Listener function
   * @return Listener handle
   */
  NT_Listener AddListener(Topic topic, unsigned int eventMask,
                          ListenerCallback listener);

  /**
   * Add a listener for changes on a subscriber. The callback
   * function is called asynchronously on a separate thread, so it's important
   * to use synchronization or atomics when accessing any shared state from the
   * callback function. This does NOT keep the subscriber active.
   *
   * @param subscriber Subscriber
   * @param eventMask Bitmask of EventFlags values
   * @param listener Listener function
   * @return Listener handle
   */
  NT_Listener AddListener(Subscriber& subscriber, unsigned int eventMask,
                          ListenerCallback listener);

  /**
   * Add a listener for changes on a subscriber. The callback
   * function is called asynchronously on a separate thread, so it's important
   * to use synchronization or atomics when accessing any shared state from the
   * callback function. This does NOT keep the subscriber active.
   *
   * @param subscriber Subscriber
   * @param eventMask Bitmask of EventFlags values
   * @param listener Listener function
   * @return Listener handle
   */
  NT_Listener AddListener(MultiSubscriber& subscriber, int eventMask,
                          ListenerCallback listener);

  /**
   * Add a listener for changes on an entry. The callback function
   * is called asynchronously on a separate thread, so it's important to use
   * synchronization or atomics when accessing any shared state from the
   * callback function.
   *
   * @param entry Entry
   * @param eventMask Bitmask of EventFlags values
   * @param listener Listener function
   * @return Listener handle
   */
  NT_Listener AddListener(const NetworkTableEntry& entry, int eventMask,
                          ListenerCallback listener);

  /**
   * Add a listener for changes to topics with names that start with any
   * of the given prefixes. The callback function is called asynchronously on a
   * separate thread, so it's important to use synchronization or atomics when
   * accessing any shared state from the callback function.
   *
   * This creates a corresponding internal subscriber with the lifetime of the
   * listener.
   *
   * @param prefixes Topic name string prefixes
   * @param eventMask Bitmask of EventFlags values
   * @param listener Listener function
   * @return Listener handle
   */
  NT_Listener AddListener(std::span<const std::string_view> prefixes,
                          int eventMask, ListenerCallback listener) {
    return ::wpi::nt::AddListener(m_handle, prefixes, eventMask,
                                  std::move(listener));
  }

  /** @} */

  /**
   * @{
   * @name Client/Server Functions
   */

  /**
   * Get the current network mode.
   *
   * @return Bitmask of NetworkMode.
   */
  unsigned int GetNetworkMode() const {
    return ::wpi::nt::GetNetworkMode(m_handle);
  }

  /**
   * Starts local-only operation.  Prevents calls to StartServer or StartClient
   * from taking effect.  Has no effect if StartServer or StartClient
   * has already been called.
   */
  void StartLocal() { ::wpi::nt::StartLocal(m_handle); }

  /**
   * Stops local-only operation.  StartServer or StartClient can be called after
   * this call to start a server or client.
   */
  void StopLocal() { ::wpi::nt::StopLocal(m_handle); }

  /**
   * Starts a server using the specified filename, listening address, and port.
   *
   * @param persist_filename  the name of the persist file to use (UTF-8 string,
   *                          null terminated)
   * @param listen_address    the address to listen on, or an empty string to
   *                          listen on any address. (UTF-8 string, null
   *                          terminated)
   * @param mdns_service      the mDNS service name to announce, or an empty
   *                          string to not announce via mDNS (UTF-8 string,
   *                          null terminated)
   * @param port              port to communicate over
   */
  void StartServer(std::string_view persist_filename = "networktables.json",
                   std::string_view listen_address = "",
                   std::string_view mdns_service = "",
                   unsigned int port = DEFAULT_PORT) {
    ::wpi::nt::StartServer(m_handle, persist_filename, listen_address,
                           mdns_service, port);
  }

  /**
   * Stops the server if it is running.
   */
  void StopServer() { ::wpi::nt::StopServer(m_handle); }

  /**
   * Starts a client.  Use SetServer, SetServerTeam, SetServerFixed, or
   * SetServerMdns to set the server name and port.
   *
   * @param identity  network identity to advertise (cannot be empty string)
   */
  void StartClient(std::string_view identity) {
    ::wpi::nt::StartClient(m_handle, identity);
  }

  /**
   * Starts a client with a time synchronization requirement.
   *
   * @param identity Network identity to advertise (must not be empty).
   * @param requireUdpTimeSync If true, only negotiate NT 4.2 and wait for
   *     UDP clock acquisition before sending values. If false, allow legacy
   *     WebSocket synchronization on NT 4.0 and 4.1.
   */
  void StartClient(std::string_view identity, bool requireUdpTimeSync) {
    ::wpi::nt::StartClient(m_handle, identity, requireUdpTimeSync);
  }

  /**
   * Stops the client if it is running.
   */
  void StopClient() { ::wpi::nt::StopClient(m_handle); }

  /**
   * Sets server address and port for client (without restarting client).
   *
   * @param server_name server name (UTF-8 string)
   * @param port        port to communicate over (0 = default)
   */
  void SetServer(std::string_view server_name, unsigned int port = 0) {
    ::wpi::nt::SetServer(m_handle, server_name, port);
  }

  /**
   * Sets server addresses and ports for client (without restarting client).
   * The client will attempt to connect to each server in round robin fashion.
   *
   * @param servers   array of server address and port pairs
   */
  void SetServer(
      std::span<const std::pair<std::string_view, unsigned int>> servers) {
    ::wpi::nt::SetServer(m_handle, servers);
  }

  /**
   * Sets server addresses and port for client (without restarting client).
   * The client will attempt to connect to each server in round robin fashion.
   *
   * @param servers   array of server names
   * @param port      port to communicate over (0 = default)
   */
  void SetServer(std::span<const std::string_view> servers,
                 unsigned int port = 0);

  /**
   * Sets server addresses and port for client (without restarting client).
   * Attempts connections to the following addresses in parallel:
   * - 10.TE.AM.2
   * - 172.26.0.1 on Windows, or 172.27.0.1 on other platforms (USB)
   * - 172.30.0.1 (WiFi)
   *
   * It also connects using matching Systemcore mDNS announcements.
   * The team-specific 10.TE.AM.2 address is only added if the team string
   * parses as an integer in the range 0 to 25599 inclusive.
   *
   * @param team        team number string
   * @param port        port to communicate over (0 = default)
   */
  void SetServerTeam(std::string_view team, unsigned int port = 0) {
    ::wpi::nt::SetServerTeam(m_handle, team, port);
  }

  /**
   * Sets server addresses and port for client (without restarting client).
   * Attempts connections to the following static addresses and hostnames in
   * parallel:
   * - 10.TE.AM.2
   * - 172.26.0.1 on Windows, or 172.27.0.1 on other platforms (USB)
   * - 172.30.0.1 (WiFi)
   * - robot.local
   *
   * It also connects using all Systemcore mDNS announcements.
   * The team-specific 10.TE.AM.2 address is only added if the team string
   * parses as an integer in the range 0 to 25599 inclusive.
   *
   * @param team        team number string
   * @param port        port to communicate over (0 = default)
   */
  void SetServerFixed(std::string_view team, unsigned int port = 0) {
    ::wpi::nt::SetServerFixed(m_handle, team, port);
  }

  /**
   * Sets server address and port for client (without restarting client).
   * Connects using a NetworkTables server announced over mDNS with the
   * specified service name.  The mDNS lookup is used only for the server
   * address; the default NetworkTables port is used.
   *
   * @param service_name mDNS service name
   */
  void SetServerMdns(std::string_view service_name) {
    ::wpi::nt::SetServerMdns(m_handle, service_name);
  }

  /**
   * Sets server address and port for client (without restarting client).
   * Connects using the fixed server address and a NetworkTables server
   * announced over mDNS with the specified service name.  The mDNS lookup is
   * used only for the server address; the specified port is used.
   *
   * @param service_name mDNS service name
   * @param server_name  server name
   * @param port         port to communicate over (0 = default)
   */
  void SetServerMdns(std::string_view service_name,
                     std::string_view server_name, unsigned int port = 0) {
    ::wpi::nt::SetServerMdns(m_handle, service_name, server_name, port);
  }

  /**
   * Sets server addresses and ports for client (without restarting client).
   * Connects using fixed server addresses and a NetworkTables server announced
   * over mDNS with the specified service name.  The mDNS lookup is used only
   * for the server address; the default NetworkTables port is used.
   *
   * @param service_name mDNS service name
   * @param servers      array of server address and port pairs
   */
  void SetServerMdns(
      std::string_view service_name,
      std::span<const std::pair<std::string_view, unsigned int>> servers) {
    ::wpi::nt::SetServerMdns(m_handle, service_name, servers);
  }

  /**
   * Sets server addresses and ports for client (without restarting client).
   * Connects using fixed server addresses and a NetworkTables server announced
   * over mDNS with the specified service name.  The mDNS lookup is used only
   * for the server address; the specified mDNS port is used.
   *
   * @param service_name mDNS service name
   * @param mdns_port    mDNS port to communicate over (0 = default)
   * @param servers      array of server address and port pairs
   */
  void SetServerMdns(
      std::string_view service_name, unsigned int mdns_port,
      std::span<const std::pair<std::string_view, unsigned int>> servers) {
    ::wpi::nt::SetServerMdns(m_handle, service_name, mdns_port, servers);
  }

  /**
   * Sets server addresses and port for client (without restarting client).
   * Connects using fixed server addresses and a NetworkTables server announced
   * over mDNS with the specified service name.  The mDNS lookup is used only
   * for the server address; the specified port is used.
   *
   * @param service_name mDNS service name
   * @param servers      array of server names
   * @param port         port to communicate over (0 = default)
   */
  void SetServerMdns(std::string_view service_name,
                     std::span<const std::string_view> servers,
                     unsigned int port = 0);

  /**
   * Disconnects the client if it's running and connected. This will
   * automatically start reconnection attempts to the current server list.
   */
  void Disconnect() { ::wpi::nt::Disconnect(m_handle); }

  /**
   * Starts requesting server address from Driver Station.
   * This connects to the Driver Station running on localhost to obtain the
   * server IP address.
   *
   * @param port server port to use in combination with IP from DS (0 = default)
   */
  void StartDSClient(unsigned int port = 0) {
    ::wpi::nt::StartDSClient(m_handle, port);
  }

  /**
   * Stops requesting server address from Driver Station.
   */
  void StopDSClient() { ::wpi::nt::StopDSClient(m_handle); }

  /**
   * Flushes all updated values immediately to the local client/server. This
   * does not flush to the network.
   */
  void FlushLocal() const { ::wpi::nt::FlushLocal(m_handle); }

  /**
   * Flushes all updated values immediately to the network.
   * @note This is rate-limited to protect the network from flooding.
   * This is primarily useful for synchronizing network updates with
   * user code.
   */
  void Flush() const { ::wpi::nt::Flush(m_handle); }

  /**
   * Get information on the currently established network connections.
   * If operating as a client, this will return either zero or one values.
   *
   * @return array of connection information
   */
  std::vector<ConnectionInfo> GetConnections() const {
    return ::wpi::nt::GetConnections(m_handle);
  }

  /**
   * Return whether or not the instance is connected to another node.
   *
   * @return True if connected.
   */
  bool IsConnected() const { return ::wpi::nt::IsConnected(m_handle); }

  /**
   * Get the time offset between server time and local time. Add this value to
   * local time to get the estimated equivalent server time. In server mode,
   * this always returns 0. In client mode, this returns the time offset only if
   * the client and server are connected and have exchanged synchronization
   * messages. Note the time offset may change over time as it is periodically
   * updated; to receive updates as events, add a listener to the "time sync"
   * event.
   *
   * @return Time offset in nanoseconds (optional)
   */
  std::optional<int64_t> GetServerTimeOffset() const {
    return ::wpi::nt::GetServerTimeOffset(m_handle);
  }

  /**
   * Gets a snapshot of the clock estimate and synchronization quality.
   *
   * @return Current synchronization status, including sample age.
   */
  TimeSyncEventData GetTimeSyncStatus() const {
    return ::wpi::nt::GetTimeSyncStatus(m_handle);
  }

  /** @} */

  /**
   * @{
   * @name Data wpi::util::Logger Functions
   */

  /**
   * Starts logging entry changes to a DataLog.
   *
   * @param log data log object; lifetime must extend until StopEntryDataLog is
   *            called or the instance is destroyed
   * @param prefix only store entries with names that start with this prefix;
   *               the prefix is not included in the data log entry name
   * @param logPrefix prefix to add to data log entry names
   * @return Data logger handle
   */
  NT_DataLogger StartEntryDataLog(wpi::log::DataLog& log,
                                  std::string_view prefix,
                                  std::string_view logPrefix) {
    return ::wpi::nt::StartEntryDataLog(m_handle, log, prefix, logPrefix);
  }

  /**
   * Stops logging entry changes to a DataLog.
   *
   * @param logger data logger handle
   */
  static void StopEntryDataLog(NT_DataLogger logger) {
    ::wpi::nt::StopEntryDataLog(logger);
  }

  /**
   * Starts logging connection changes to a DataLog.
   *
   * @param log data log object; lifetime must extend until
   *            StopConnectionDataLog is called or the instance is destroyed
   * @param name data log entry name
   * @return Data logger handle
   */
  NT_ConnectionDataLogger StartConnectionDataLog(wpi::log::DataLog& log,
                                                 std::string_view name) {
    return ::wpi::nt::StartConnectionDataLog(m_handle, log, name);
  }

  /**
   * Stops logging connection changes to a DataLog.
   *
   * @param logger data logger handle
   */
  static void StopConnectionDataLog(NT_ConnectionDataLogger logger) {
    ::wpi::nt::StopConnectionDataLog(logger);
  }

  /** @} */

  /**
   * @{
   * @name wpi::util::Logger Functions
   */

  /**
   * Add logger callback function.  By default, log messages are sent to stderr;
   * this function sends log messages with the specified levels to the provided
   * callback function instead.  The callback function will only be called for
   * log messages with level greater than or equal to minLevel and less than or
   * equal to maxLevel; messages outside this range will be silently ignored.
   *
   * @param minLevel    minimum log level
   * @param maxLevel    maximum log level
   * @param func        callback function
   * @return Listener handle
   */
  NT_Listener AddLogger(unsigned int minLevel, unsigned int maxLevel,
                        ListenerCallback func) {
    return ::wpi::nt::AddLogger(m_handle, minLevel, maxLevel, std::move(func));
  }

  /** @} */

  /**
   * @{
   * @name Schema Functions
   */

  /**
   * Returns whether there is a data schema already registered with the given
   * name. This does NOT perform a check as to whether the schema has already
   * been published by another node on the network.
   *
   * @param name Name (the string passed as the data type for topics using this
   *             schema)
   * @return True if schema already registered
   */
  bool HasSchema(std::string_view name) const {
    return ::wpi::nt::HasSchema(m_handle, name);
  }

  /**
   * Registers a data schema.  Data schemas provide information for how a
   * certain data type string can be decoded.  The type string of a data schema
   * indicates the type of the schema itself (e.g. "protobuf" for protobuf
   * schemas, "struct" for struct schemas, etc). In NetworkTables, schemas are
   * published just like normal topics, with the name being generated from the
   * provided name: "/.schema/<name>".  Duplicate calls to this function with
   * the same name are silently ignored.
   *
   * @param name Name (the string passed as the data type for topics using this
   *             schema)
   * @param type Type of schema (e.g. "protobuf", "struct", etc)
   * @param schema Schema data
   */
  void AddSchema(std::string_view name, std::string_view type,
                 std::span<const uint8_t> schema) {
    ::wpi::nt::AddSchema(m_handle, name, type, schema);
  }

  /**
   * Registers a data schema.  Data schemas provide information for how a
   * certain data type string can be decoded.  The type string of a data schema
   * indicates the type of the schema itself (e.g. "protobuf" for protobuf
   * schemas, "struct" for struct schemas, etc). In NetworkTables, schemas are
   * published just like normal topics, with the name being generated from the
   * provided name: "/.schema/<name>".  Duplicate calls to this function with
   * the same name are silently ignored.
   *
   * @param name Name (the string passed as the data type for topics using this
   *             schema)
   * @param type Type of schema (e.g. "protobuf", "struct", etc)
   * @param schema Schema data
   */
  void AddSchema(std::string_view name, std::string_view type,
                 std::string_view schema) {
    ::wpi::nt::AddSchema(m_handle, name, type, schema);
  }

// Suppress unused-lambda-capture warning on AddSchema() call
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-lambda-capture"
#endif

  /**
   * Registers a protobuf schema. Duplicate calls to this function with the same
   * name are silently ignored.
   *
   * @tparam T protobuf serializable type
   * @param msg protobuf message
   */
  template <wpi::util::ProtobufSerializable T>
  void AddProtobufSchema(wpi::util::ProtobufMessage<T>& msg) {
    msg.ForEachProtobufDescriptor(
        [this](auto typeString) { return HasSchema(typeString); },
        [this](auto typeString, auto schema) {
          AddSchema(typeString, "proto:FileDescriptorProto", schema);
        });
  }

  /**
   * Registers a struct schema. Duplicate calls to this function with the same
   * name are silently ignored.
   *
   * @tparam T struct serializable type
   * @param info optional struct type info
   */
  template <typename T, typename... I>
    requires wpi::util::StructSerializable<T, I...>
  void AddStructSchema(const I&... info) {
    wpi::util::ForEachStructSchema<T>(
        [this](auto typeString, auto schema) {
          AddSchema(typeString, "structschema", schema);
        },
        info...);
  }

#ifdef __clang__
#pragma clang diagnostic pop
#endif

  /**
   * Equality operator.  Returns true if both instances refer to the same
   * native handle.
   */
  bool operator==(const NetworkTableInstance&) const = default;

 private:
  /* Native handle */
  NT_Inst m_handle{0};
};

}  // namespace wpi::nt
