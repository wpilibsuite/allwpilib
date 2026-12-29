// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <algorithm>
#include <condition_variable>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "wpi/util/Compiler.hpp"
#include "wpi/util/detail/WaitSignal.hpp"
#include "wpi/util/scope"
#include "wpi/util/spinlock.hpp"

namespace wpi::hal {

namespace impl {

class SimCallbackRegistryBase {
 public:
  using RawFunctor = void (*)();

  void Cancel(int32_t uid) {
    std::unique_lock lock(m_mutex);
    if (!m_callbacks || uid <= 0) {
      return;
    }
    std::erase_if(m_callbacks->listeners,
                  [=](const auto& cb) { return cb.uid == uid; });
    WaitForCallbacks(lock, {uid - 1, uid});
  }

  void Reset() {
    std::unique_lock lock(m_mutex);
    DoReset(lock);
  }

  // Detach listeners while the caller holds its data lock. Run the returned
  // wait after releasing that lock, while the registry is still alive.
  [[nodiscard]]
  auto ResetDeferred() {
    std::scoped_lock lock(m_mutex);
    return [this, range = DetachListeners()] {
      Lock lock(m_mutex);
      WaitForCallbacks(lock, range);
    };
  }

  wpi::util::recursive_spinlock& GetMutex() { return m_mutex; }

 protected:
  using Lock = std::unique_lock<wpi::util::recursive_spinlock>;

  // A notification covers (after, last]. Never reuse a UID, even on reset.
  // This lets us skip canceled callbacks and exclude later registrations
  // without copying a list of potentially dangling user pointers.
  struct Range {
    int32_t after = 0;
    int32_t last = 0;

    bool Contains(int32_t uid) const { return uid > after && uid <= last; }
  };

  int32_t DoRegister(RawFunctor callback, void* param) {
    if (!callback) {
      return -1;
    }
    if (!m_callbacks) {
      m_callbacks = std::make_unique<Callbacks>();
    }
    if (m_callbacks->lastUid == (std::numeric_limits<int32_t>::max)()) {
      return -1;
    }
    auto uid = ++m_callbacks->lastUid;
    m_callbacks->listeners.push_back({uid, callback, param});
    return uid;
  }

  void DoReset(Lock& lock) { WaitForCallbacks(lock, DetachListeners()); }

  // Called while the value and its list of subscribers are locked together.
  Range DoSnapshot() const {
    if (!m_callbacks || m_callbacks->listeners.empty()) {
      return {};
    }
    return {0, m_callbacks->lastUid};
  }

  template <typename F>
  void DoInvoke(Range range, F&& invoke) const {
    if (range.last <= range.after) {
      return;
    }
    Lock lock(m_mutex);
    if (!m_callbacks) {
      return;
    }
    auto& callbacks = *m_callbacks;
    while (range.after < range.last) {
      // User code can register, cancel, reset, or invoke recursively. Look
      // up each listener afresh and only pin the one about to be called.
      auto it = std::ranges::upper_bound(callbacks.listeners, range.after, {},
                                         &Listener::uid);
      if (it == callbacks.listeners.end() || it->uid > range.last) {
        break;
      }
      auto cb = *it;
      range.after = cb.uid;
      ActiveCall call{cb.uid, std::this_thread::get_id()};
      callbacks.active.push_back(&call);
      lock.unlock();
      wpi::util::scope_exit finish{[&] {
        lock.lock();
        std::erase(callbacks.active, &call);
        if (callbacks.waiters) {
          callbacks.finished.notify_all();
        }
      }};
      invoke(cb.callback, cb.param);
    }
  }

  mutable wpi::util::recursive_spinlock m_mutex;

 private:
  struct Listener {
    int32_t uid;
    RawFunctor callback;
    void* param;
  };

  struct ActiveCall {
    int32_t uid;
    std::thread::id thread;
    Range waitingFor{};
  };

  struct Callbacks {
    int32_t lastUid = 0;
    std::vector<Listener> listeners;
    std::vector<ActiveCall*> active;
    std::condition_variable_any finished;
    int waiters = 0;
  };

  Range DetachListeners() {
    if (!m_callbacks) {
      return {};
    }
    // Include calls still draining from an earlier reset, but exclude any
    // listeners registered between detaching and waiting.
    m_callbacks->listeners.clear();
    return {0, m_callbacks->lastUid};
  }

  // Cancel and reset must drain calls that are using the caller's void*.
  // Keep tracking them even after removal so a concurrent cancel also waits.
  void WaitForCallbacks(Lock& lock, Range range) {
    if (!range.last) {
      return;
    }
    auto& callbacks = *m_callbacks;
    auto current = std::this_thread::get_id();
    auto onCurrentThread = [&](Range target) {
      return target.last &&
             std::ranges::any_of(callbacks.active, [&](auto* call) {
               return call->thread == current && target.Contains(call->uid);
             });
    };
    // Record the wait on every nested invocation on this thread. A competing
    // self-cancel can then unwind without skipping other pinned callbacks,
    // even when an external reset already removed their registration.
    auto setWait = [&](Range target) {
      for (auto* call : callbacks.active) {
        if (call->thread == current) {
          call->waitingFor = target;
        }
      }
    };
    setWait(range);
    ++callbacks.waiters;
    callbacks.finished.wait(lock, [&] {
      bool drained = std::ranges::none_of(callbacks.active, [&](auto* call) {
        return range.Contains(call->uid) && call->thread != current &&
               !onCurrentThread(call->waitingFor);
      });
      if (!drained) {
        wpi::util::detail::SignalWait();
      }
      return drained;
    });
    --callbacks.waiters;
    setWait({});
  }

  std::unique_ptr<Callbacks> m_callbacks;
};

}  // namespace impl

/**
 * Simulation callbacks run synchronously on the invoking thread without
 * the registry lock. Concurrent invocations can call the same listener.
 * Cancellation prevents new calls and waits for active calls on other
 * threads. A callback canceling itself must keep its data alive until it
 * returns. Avoid cyclic waits when canceling from callbacks.
 *
 * @tparam CallbackFunction callback function type (e.g. HAL_BufferCallback)
 * @tparam GetName function that returns a const char* for the name
 */
template <typename CallbackFunction, const char* (*GetName)()>
class SimCallbackRegistry : public impl::SimCallbackRegistryBase {
 public:
  int32_t Register(CallbackFunction callback, void* param) {
    std::scoped_lock lock(m_mutex);
    return DoRegister(reinterpret_cast<RawFunctor>(callback), param);
  }

  // Capture the subscribers while the caller still holds its data lock.
  // Invoke the result after releasing that lock, while the registry is alive.
  auto Snapshot() const {
    std::scoped_lock lock(m_mutex);
    return [this, range = DoSnapshot()](auto&&... args) {
      this->InvokeRange(range, std::forward<decltype(args)>(args)...);
    };
  }

  template <typename... U>
  void InvokeOne(int32_t uid, U&&... u) const {
    if (uid > 0) {
      InvokeRange({uid - 1, uid}, std::forward<U>(u)...);
    }
  }

  template <typename... U>
  void Invoke(U&&... u) const {
    Snapshot()(std::forward<U>(u)...);
  }

  template <typename... U>
  LLVM_ATTRIBUTE_ALWAYS_INLINE void operator()(U&&... u) const {
    return Invoke(std::forward<U>(u)...);
  }

 private:
  template <typename... U>
  void InvokeRange(Range range, U&&... u) const {
    DoInvoke(range, [&](RawFunctor callback, void* param) {
      reinterpret_cast<CallbackFunction>(callback)(GetName(), param,
                                                   std::forward<U>(u)...);
    });
  }
};

/**
 * Define a name functor for use with SimCallbackRegistry.
 * This creates a function named GetNAMEName() that returns "NAME".
 * @param NAME the name to return
 */
#define HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(NAME)           \
  static LLVM_ATTRIBUTE_ALWAYS_INLINE constexpr const char* \
  Get##NAME##Name() {                                       \
    return #NAME;                                           \
  }

/**
 * Define a standard C API for SimCallbackRegistry.
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      int32_t index, TYPE callback, void* param)
 * - void NS_CancelCAPINAMECallback(int32_t index, int32_t uid)
 *
 * @param TYPE the underlying callback type (e.g. HAL_BufferCallback)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param DATA the backing data array
 * @param LOWERNAME the lowercase name of the backing data registry
 */
#define HAL_SIMCALLBACKREGISTRY_DEFINE_CAPI(TYPE, NS, CAPINAME, DATA,     \
                                            LOWERNAME)                    \
  int32_t NS##_Register##CAPINAME##Callback(int32_t index, TYPE callback, \
                                            void* param) {                \
    return DATA[index].LOWERNAME.Register(callback, param);               \
  }                                                                       \
                                                                          \
  void NS##_Cancel##CAPINAME##Callback(int32_t index, int32_t uid) {      \
    DATA[index].LOWERNAME.Cancel(uid);                                    \
  }

/**
 * Define a standard C API for SimCallbackRegistry (no index variant).
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(TYPE callback, void* param)
 * - void NS_CancelCAPINAMECallback(int32_t uid)
 *
 * @param TYPE the underlying callback type (e.g. HAL_BufferCallback)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param DATA the backing data pointer
 * @param LOWERNAME the lowercase name of the backing data registry
 */
#define HAL_SIMCALLBACKREGISTRY_DEFINE_CAPI_NOINDEX(TYPE, NS, CAPINAME, DATA, \
                                                    LOWERNAME)                \
  int32_t NS##_Register##CAPINAME##Callback(TYPE callback, void* param) {     \
    return DATA->LOWERNAME.Register(callback, param);                         \
  }                                                                           \
                                                                              \
  void NS##_Cancel##CAPINAME##Callback(int32_t uid) {                         \
    DATA->LOWERNAME.Cancel(uid);                                              \
  }

/**
 * Define a stub standard C API for SimCallbackRegistry.
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      int32_t index, TYPE callback, void* param)
 * - void NS_CancelCAPINAMECallback(int32_t index, int32_t uid)
 *
 * @param TYPE the underlying callback type (e.g. HAL_BufferCallback)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 */
#define HAL_SIMCALLBACKREGISTRY_STUB_CAPI(TYPE, NS, CAPINAME)             \
  int32_t NS##_Register##CAPINAME##Callback(int32_t index, TYPE callback, \
                                            void* param) {                \
    return 0;                                                             \
  }                                                                       \
                                                                          \
  void NS##_Cancel##CAPINAME##Callback(int32_t index, int32_t uid) {}

/**
 * Define a stub standard C API for SimCallbackRegistry (no index variant).
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(TYPE callback, void* param)
 * - void NS_CancelCAPINAMECallback(int32_t uid)
 *
 * @param TYPE the underlying callback type (e.g. HAL_BufferCallback)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 */
#define HAL_SIMCALLBACKREGISTRY_STUB_CAPI_NOINDEX(TYPE, NS, CAPINAME)     \
  int32_t NS##_Register##CAPINAME##Callback(TYPE callback, void* param) { \
    return 0;                                                             \
  }                                                                       \
                                                                          \
  void NS##_Cancel##CAPINAME##Callback(int32_t uid) {}

}  // namespace wpi::hal
