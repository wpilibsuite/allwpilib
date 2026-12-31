// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "wpi/tunables/CustomTunable.hpp"
#include "wpi/tunables/detail/TunableTypeValue.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::tunables {

class ComplexTunable;
class TunableBackend;
template <typename T, typename... I>
class Tunable;
struct TunableConfig;

namespace detail {
class TunableBase;
class TunableMemberBase;
}  // namespace detail

class TunableRegistry final {
  friend class ComplexTunable;

 public:
  TunableRegistry() = delete;

  struct TunableInfo {
    detail::TunableBase* tunable;
    const TunableConfig* config;
    detail::TunableTypeValue type;

    explicit operator bool() const { return tunable != nullptr; }

    bool IsChanged() const;
    void ResetChanged();
  };

  /**
   * Set function used for reporting warning messages (e.g. type mismatches).
   *
   * The same reporting function may be called concurrently and must not throw.
   * Synchronize access to mutable state, including captures.
   *
   * @param func reporting function; pass null to use default
   */
  static void SetReportWarning(std::function<void(std::string_view)> func);

  /**
   * Get function used for reporting warning messages.
   * The returned function shares the current handler's state and remains
   * valid if the handler is replaced.
   *
   * @return reporting function
   */
  static std::function<void(std::string_view)> GetReportWarning();

  /**
   * Report a warning message (e.g. type mismatch).
   *
   * @param msg warning message
   */
  static void ReportWarning(std::string_view msg);

  /**
   * Registers a backend for creating tunables. When calling GetBackend(), the
   * longest prefix match is used.
   *
   * @param prefix prefix for tunables covered by this backend
   * @param backend backend
   */
  static void RegisterBackend(std::string_view prefix,
                              std::shared_ptr<TunableBackend> backend);

  /**
   * Gets the backend for creating a tunable. Should generally only be used
   * internally or by custom backends.
   *
   * @param path full name
   * @return tunable backend, or a no-op backend if no match
   */
  static std::shared_ptr<TunableBackend> GetBackend(std::string_view path);

  /**
   * Publishes a tunable.
   *
   * @param path normalized path
   * @param tunable the tunable
   * @return true if the backend accepted the tunable
   */
  static bool Publish(std::string_view path, detail::TunableBase& tunable);

  /**
   * Publishes a complex tunable.
   *
   * @param path normalized path
   * @param tunable the complex tunable
   * @return true if the backend accepted the tunable
   */
  static bool Publish(std::string_view path, ComplexTunable& tunable);

  /**
   * Publishes a tunable for a member variable of a complex tunable.
   *
   * @param path normalized path
   * @param tunable the complex tunable object
   * @param member the member tunable for the member variable
   * @return true if the backend accepted the tunable
   */
  static bool Publish(std::string_view path, ComplexTunable* tunable,
                      std::unique_ptr<detail::TunableMemberBase> member);

  /**
   * Removes a tunable and any descendant tunables.
   * @param path normalized path
   */
  static void Remove(std::string_view path);

  /** Updates all tunable values from backends. */
  static void Update();

  /**
   * Notifies registered backends that a tunable has become dirty.
   *
   * @param uid tunable uid
   */
  static void NotifyChanged(uint32_t uid);

  /**
   * Records that a backend successfully applied one tuning input to a tunable.
   *
   * TunableBackend implementations should call this exactly once after each
   * accepted remote tuning input has been applied to the tunable value, before
   * scheduling any corresponding onTune callback. Rejected inputs and writes
   * ignored due to immutability should not call this method.
   *
   * @param uid tunable uid
   */
  static void RecordTuneApplied(uint32_t uid);

  /**
   * Returns a tunable's current tuning revision token.
   *
   * The token starts at zero and changes once for each tuning input that a
   * backend successfully applies to this tunable or one of its descendant
   * tunables. Direct local Set() calls, assignment, in-place mutation, and
   * getter refreshes do not change it. Reading the token does not consume or
   * reset it, so independent observers can each store a previous token and
   * compare it to the current value with !=.
   *
   * Treat this as a 64-bit equality token. Do not rely on ordering or sign.
   * This getter follows the same threading model as the rest of the tunable API
   * and does not make tunable access thread-safe.
   *
   * The revision is stored in the registry record for registered tunables. Unit
   * tests that call TunableRegistry::Reset() while a tunable is still alive
   * discard that record; such stale objects report zero until they are
   * re-created or otherwise re-registered.
   *
   * @param tunable tunable
   * @return current tuning revision token
   */
  static uint64_t GetTuneRevision(const detail::TunableBase& tunable);

  /**
   * Returns a complex tunable's current tuning revision token.
   *
   * This is the same token returned for the underlying registry record, and it
   * also advances when a backend successfully applies tuning input to a
   * descendant child tunable.
   *
   * @param tunable complex tunable
   * @return current tuning revision token
   */
  static uint64_t GetTuneRevision(const ComplexTunable& tunable);

  /**
   * Returns a custom tunable adapter's current tuning revision token.
   *
   * This forwards through GetInnerTunable(), so custom and units-backed
   * adapters share the same revision history as the native tunable they
   * publish.
   *
   * @param tunable custom tunable adapter
   * @return current tuning revision token
   */
  template <typename T>
    requires requires(const T& tunable) {
      { tunable.GetInnerTunable() } -> detail::IsTunableBaseReference;
    }
  static uint64_t GetTuneRevision(const T& tunable) {
    return GetTuneRevision(tunable.GetInnerTunable());
  }

  /**
   * Resets a tunable's changed flag after the current update cycle finishes.
   *
   * Backends should call this after publishing a changed tunable so every alias
   * in every backend can observe the shared changed flag before it is cleared.
   *
   * @param uid tunable uid
   */
  static void ResetChangedAfterUpdate(uint32_t uid);

  /**
   * Runs a callback after the current update cycle finishes resetting changed
   * flags.
   *
   * Backends should use this for callbacks that react to tuned values so
   * callback mutations are observed as new changes in the next update cycle.
   *
   * @param callback callback to run; must not throw
   */
  static void RunAfterUpdate(std::function<void()> callback);

  /**
   * Get the mutex used during Update() execution.
   *
   * As tunables are not thread-safe, this is designed to allow external
   * synchronization for tunables used in secondary threads outside of the robot
   * main loop.
   *
   * Every competing access, including main-loop access, must use this mutex or
   * another safe handoff. The mutex is held while backends and user callbacks
   * run, so critical sections should be short. References returned by a
   * tunable must not be used after releasing the mutex if another thread can
   * access the value.
   *
   * Note the returned mutex is recursive, so registry operations invoked from
   * an update callback on the same thread can re-enter it. It still does not
   * make tunable objects themselves thread-safe.
   *
   * @return mutex
   */
  static wpi::util::recursive_mutex& GetUpdateMutex();

  /**
   * Clear all registered backends. Should typically only be used by unit test
   * code.
   *
   * This also clears registry-stored tune revision records. Tunables that stay
   * alive across Reset() have stale registration identities and report a zero
   * revision until they are re-created or otherwise re-registered.
   */
  static void Reset();

  /**
   * Gets tunable and its config and type by uid.
   *
   * @param uid tunable uid
   * @return tuple of tunable, config, and type value, or nullptr tunable if not
   * found
   */
  static TunableInfo GetTunable(uint32_t uid);

  /**
   * Registers tunable and its config. Should generally only be used by
   * TunableBase.
   *
   * @param tunable tunable
   * @param config tunable config
   * @param type tunable type
   * @return tunable uid
   */
  static uint32_t RegisterTunable(detail::TunableBase* tunable,
                                  const TunableConfig* config,
                                  detail::TunableTypeValue type);

  /**
   * Moves config parent pointers from one ComplexTunable object to another.
   * Should generally only be used by ComplexTunable.
   *
   * @param oldParent old parent object
   * @param newParent new parent object
   */
  static void MoveTunableCallbackParent(ComplexTunable* oldParent,
                                        ComplexTunable* newParent);

  /**
   * Unregisters tunable. Should generally only be used by TunableBase.
   *
   * @param uid tunable uid
   */
  static void UnregisterTunable(uint32_t uid);

  /**
   * Moves tunable to a new pointer. Should generally only be used by
   * TunableBase.
   *
   * @param uid tunable uid
   * @param tunable new tunable pointer
   */
  static void MoveTunable(uint32_t uid, detail::TunableBase* tunable);

 private:
  /**
   * Publishes a tunable and reports whether the backend accepted it.
   *
   * @param path normalized path
   * @param tunable the tunable
   * @return true if the backend accepted the tunable
   */
  static bool PublishImpl(std::string_view path, detail::TunableBase& tunable);

  /**
   * Prepares a complex tunable for move assignment.
   *
   * If both source and destination are registered, the destination's current
   * registration is unregistered so base move assignment transfers the source
   * registration instead of retaining the destination registration.
   *
   * @param destination destination tunable
   * @param source source tunable
   */
  static void PrepareComplexMoveAssignment(detail::TunableBase& destination,
                                           detail::TunableBase& source);

  /**
   * Publishes a child tunable under every currently published path for a
   * complex tunable. Should generally only be used by ComplexTunable.
   *
   * @param parent the parent complex tunable
   * @param name the child name
   * @param tunable the child tunable
   */
  static void PublishChild(ComplexTunable& parent, std::string_view name,
                           detail::TunableBase& tunable);

  /**
   * Publishes a child complex tunable under every currently published path for
   * a complex tunable. Should generally only be used by ComplexTunable.
   *
   * @param parent the parent complex tunable
   * @param name the child name
   * @param tunable the child complex tunable
   */
  static void PublishChild(ComplexTunable& parent, std::string_view name,
                           ComplexTunable& tunable);

  /**
   * Removes a child tunable from every currently published path for a complex
   * tunable. Should generally only be used by ComplexTunable.
   *
   * @param parent the parent complex tunable
   * @param name the child name
   */
  static void RemoveChild(ComplexTunable& parent, std::string_view name);

  /**
   * Marks a child tunable as locally changed. Should generally only be used by
   * ComplexTunable.
   *
   * @param parent the parent complex tunable
   * @param name the child name
   */
  static void SetChildChanged(ComplexTunable& parent, std::string_view name);
};

namespace detail {

/**
 * Sets a callback that runs at the start of TunableRegistry::Update().
 *
 * <p>This is intended for language bindings that own tunable value state
 * outside the native registry and need to copy that state into native tunables
 * before backends publish values.
 *
 * @param callback callback to run before each update; pass null to clear
 */
void SetTunableRegistryPreUpdateCallback(std::function<void()> callback);

}  // namespace detail

}  // namespace wpi::tunables
