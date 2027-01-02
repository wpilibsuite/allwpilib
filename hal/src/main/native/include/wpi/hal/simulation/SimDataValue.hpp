// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <mutex>

#include "wpi/hal/simulation/NotifyListener.h"
#include "wpi/hal/simulation/SimCallbackRegistry.hpp"
#include "wpi/util/Compiler.hpp"
#include "wpi/util/spinlock.hpp"

namespace wpi::hal {

namespace impl {
template <typename T, HAL_Value (*MakeValue)(T)>
class SimDataValueBase : protected SimCallbackRegistryBase {
 public:
  explicit SimDataValueBase(T value) : m_value(value) {}

  LLVM_ATTRIBUTE_ALWAYS_INLINE void CancelCallback(int32_t uid) { Cancel(uid); }

  T Get() const {
    std::scoped_lock lock(m_mutex);
    return m_value;
  }

  LLVM_ATTRIBUTE_ALWAYS_INLINE operator T() const { return Get(); }  // NOLINT

  void Reset(T value) {
    Lock lock(m_mutex);
    m_value = value;
    DoReset(lock);
  }

  wpi::util::recursive_spinlock& GetMutex() { return m_mutex; }

 protected:
  int32_t DoRegisterCallback(HAL_NotifyCallback callback, void* param,
                             HAL_Bool initialNotify, const char* name) {
    std::unique_lock lock(m_mutex);
    int32_t newUid = DoRegister(reinterpret_cast<RawFunctor>(callback), param);
    if (initialNotify && newUid > 0) {
      auto value = m_value;
      lock.unlock();
      DoNotify({newUid - 1, newUid}, value, name);
    }
    return newUid;
  }

  auto DoSetDeferred(T value, const char* name) {
    std::scoped_lock lock(m_mutex);
    Range callbacks;
    if (m_value != value) {
      m_value = value;
      callbacks = DoSnapshot();
    }
    return [this, callbacks, value, name] {
      if (callbacks.last) {
        DoNotify(callbacks, value, name);
      }
    };
  }

  bool DoSetNoNotify(T value) {
    std::scoped_lock lock(this->m_mutex);
    if (m_value == value) {
      return false;
    }
    m_value = value;
    return true;
  }

  void DoNotify(Range callbacks, T value, const char* name) const {
    HAL_Value halValue = MakeValue(value);
    DoInvoke(callbacks, [&](RawFunctor callback, void* param) {
      reinterpret_cast<HAL_NotifyCallback>(callback)(name, param, &halValue);
    });
  }

  T m_value;
};
}  // namespace impl

/**
 * Simulation data value wrapper.  Provides callback functionality when the
 * data value is changed.
 *
 * @tparam T value type (e.g. double)
 * @tparam MakeValue function that takes a T and returns a HAL_Value
 * @tparam GetName function that returns a const char* for the name
 * @tparam GetDefault function that returns the default T (used only for
 *                    default constructor)
 */
template <typename T, HAL_Value (*MakeValue)(T), const char* (*GetName)(),
          T (*GetDefault)() = nullptr>
class SimDataValue final : public impl::SimDataValueBase<T, MakeValue> {
 public:
// FIXME: GCC gives the false positive "the address of <GetDefault> will never
// be NULL" because it doesn't realize the default template parameter can make
// GetDefault nullptr. Fixed in GCC 13.
// https://gcc.gnu.org/bugzilla/show_bug.cgi?id=94554
// https://gcc.gnu.org/bugzilla/show_bug.cgi?id=105885
#if __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Waddress"
#endif  // __GNUC__
  SimDataValue()
      : impl::SimDataValueBase<T, MakeValue>(
            GetDefault != nullptr ? GetDefault() : T()) {}
#if __GNUC__
#pragma GCC diagnostic pop
#endif  // __GNUC__
  explicit SimDataValue(T value)
      : impl::SimDataValueBase<T, MakeValue>(value) {}

  LLVM_ATTRIBUTE_ALWAYS_INLINE int32_t RegisterCallback(
      HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify) {
    return this->DoRegisterCallback(callback, param, initialNotify, GetName());
  }

  LLVM_ATTRIBUTE_ALWAYS_INLINE void Set(T value) { SetDeferred(value)(); }

  /**
   * Set the value without invoking registered callbacks.
   *
   * @param value the new value
   * @return true if the value changed
   */
  LLVM_ATTRIBUTE_ALWAYS_INLINE bool SetNoNotify(T value) {
    return this->DoSetNoNotify(value);
  }

  /**
   * Set the value now and return a notification to run after releasing an
   * outer lock. The value must outlive the notification.
   */
  auto SetDeferred(T value) { return this->DoSetDeferred(value, GetName()); }

  /** Invoke registered callbacks with the current value. */
  void Notify() {
    std::unique_lock lock(this->m_mutex);
    auto callbacks = this->DoSnapshot();
    auto value = this->m_value;
    lock.unlock();
    this->DoNotify(callbacks, value, GetName());
  }

  LLVM_ATTRIBUTE_ALWAYS_INLINE SimDataValue& operator=(T value) {
    Set(value);
    return *this;
  }
};

/**
 * Define a name functor for use with SimDataValue.
 * This creates a function named GetNAMEName() that returns "NAME".
 * @param NAME the name to return
 */
#define HAL_SIMDATAVALUE_DEFINE_NAME(NAME)                  \
  static LLVM_ATTRIBUTE_ALWAYS_INLINE constexpr const char* \
  Get##NAME##Name() {                                       \
    return #NAME;                                           \
  }

/**
 * Define a standard C API for simulation data.
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      int32_t index, HAL_NotifyCallback callback, void* param,
 *      HAL_Bool initialNotify)
 * - void NS_CancelCAPINAMECallback(int32_t index, int32_t uid)
 * - TYPE NS_GetCAPINAME(int32_t index)
 * - void NS_SetCAPINAME(int32_t index, TYPE value)
 *
 * @param TYPE the underlying value type (e.g. double)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param DATA the backing data array
 * @param LOWERNAME the lowercase name of the backing data variable
 */
#define HAL_SIMDATAVALUE_DEFINE_CAPI(TYPE, NS, CAPINAME, DATA, LOWERNAME)   \
  HAL_SIMDATAVALUE_DEFINE_CAPI_CHECKED(TYPE, NS, CAPINAME, DATA, LOWERNAME, \
                                       true)

// VALID is evaluated with the caller's index before accessing DATA.
#define HAL_SIMDATAVALUE_DEFINE_CAPI_CHECKED(TYPE, NS, CAPINAME, DATA, \
                                             LOWERNAME, VALID)         \
  int32_t NS##_Register##CAPINAME##Callback(                           \
      int32_t index, HAL_NotifyCallback callback, void* param,         \
      HAL_Bool initialNotify) {                                        \
    if (!(VALID)) {                                                    \
      return 0;                                                        \
    }                                                                  \
    return DATA[index].LOWERNAME.RegisterCallback(callback, param,     \
                                                  initialNotify);      \
  }                                                                    \
                                                                       \
  void NS##_Cancel##CAPINAME##Callback(int32_t index, int32_t uid) {   \
    if (!(VALID)) {                                                    \
      return;                                                          \
    }                                                                  \
    DATA[index].LOWERNAME.CancelCallback(uid);                         \
  }                                                                    \
                                                                       \
  TYPE NS##_Get##CAPINAME(int32_t index) {                             \
    if (!(VALID)) {                                                    \
      return {};                                                       \
    }                                                                  \
    return DATA[index].LOWERNAME;                                      \
  }                                                                    \
                                                                       \
  void NS##_Set##CAPINAME(int32_t index, TYPE LOWERNAME) {             \
    if (!(VALID)) {                                                    \
      return;                                                          \
    }                                                                  \
    DATA[index].LOWERNAME = LOWERNAME;                                 \
  }

/**
 * Define a standard C API for simulation data (channel variant).
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      int32_t index, int32_t channel, HAL_NotifyCallback callback,
 *      void* param, HAL_Bool initialNotify)
 * - void NS_CancelCAPINAMECallback(int32_t index, int32_t channel, int32_t uid)
 * - TYPE NS_GetCAPINAME(int32_t index, int32_t channel)
 * - void NS_SetCAPINAME(int32_t index, int32_t channel, TYPE value)
 *
 * @param TYPE the underlying value type (e.g. double)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param DATA the backing data array
 * @param LOWERNAME the lowercase name of the backing data variable array
 */
#define HAL_SIMDATAVALUE_DEFINE_CAPI_CHANNEL(TYPE, NS, CAPINAME, DATA,   \
                                             LOWERNAME)                  \
  HAL_SIMDATAVALUE_DEFINE_CAPI_CHANNEL_CHECKED(TYPE, NS, CAPINAME, DATA, \
                                               LOWERNAME, true)

// VALID is evaluated with the caller's index and channel before accessing DATA.
#define HAL_SIMDATAVALUE_DEFINE_CAPI_CHANNEL_CHECKED(TYPE, NS, CAPINAME, DATA, \
                                                     LOWERNAME, VALID)         \
  int32_t NS##_Register##CAPINAME##Callback(                                   \
      int32_t index, int32_t channel, HAL_NotifyCallback callback,             \
      void* param, HAL_Bool initialNotify) {                                   \
    if (!(VALID)) {                                                            \
      return 0;                                                                \
    }                                                                          \
    return DATA[index].LOWERNAME[channel].RegisterCallback(callback, param,    \
                                                           initialNotify);     \
  }                                                                            \
                                                                               \
  void NS##_Cancel##CAPINAME##Callback(int32_t index, int32_t channel,         \
                                       int32_t uid) {                          \
    if (!(VALID)) {                                                            \
      return;                                                                  \
    }                                                                          \
    DATA[index].LOWERNAME[channel].CancelCallback(uid);                        \
  }                                                                            \
                                                                               \
  TYPE NS##_Get##CAPINAME(int32_t index, int32_t channel) {                    \
    if (!(VALID)) {                                                            \
      return {};                                                               \
    }                                                                          \
    return DATA[index].LOWERNAME[channel];                                     \
  }                                                                            \
                                                                               \
  void NS##_Set##CAPINAME(int32_t index, int32_t channel, TYPE LOWERNAME) {    \
    if (!(VALID)) {                                                            \
      return;                                                                  \
    }                                                                          \
    DATA[index].LOWERNAME[channel] = LOWERNAME;                                \
  }

/**
 * Define a standard C API for simulation data (no index variant).
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify)
 * - void NS_CancelCAPINAMECallback(int32_t uid)
 * - TYPE NS_GetCAPINAME(void)
 * - void NS_SetCAPINAME(TYPE value)
 *
 * @param TYPE the underlying value type (e.g. double)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param DATA the backing data pointer
 * @param LOWERNAME the lowercase name of the backing data variable
 */
#define HAL_SIMDATAVALUE_DEFINE_CAPI_NOINDEX(TYPE, NS, CAPINAME, DATA,       \
                                             LOWERNAME)                      \
  int32_t NS##_Register##CAPINAME##Callback(                                 \
      HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify) {    \
    return DATA->LOWERNAME.RegisterCallback(callback, param, initialNotify); \
  }                                                                          \
                                                                             \
  void NS##_Cancel##CAPINAME##Callback(int32_t uid) {                        \
    DATA->LOWERNAME.CancelCallback(uid);                                     \
  }                                                                          \
                                                                             \
  TYPE NS##_Get##CAPINAME(void) {                                            \
    return DATA->LOWERNAME;                                                  \
  }                                                                          \
                                                                             \
  void NS##_Set##CAPINAME(TYPE LOWERNAME) {                                  \
    DATA->LOWERNAME = LOWERNAME;                                             \
  }

/**
 * Define a stub standard C API for simulation data.
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      int32_t index, HAL_NotifyCallback callback, void* param,
 *      HAL_Bool initialNotify)
 * - void NS_CancelCAPINAMECallback(int32_t index, int32_t uid)
 * - TYPE NS_GetCAPINAME(int32_t index)
 * - void NS_SetCAPINAME(int32_t index, TYPE value)
 *
 * @param TYPE the underlying value type (e.g. double)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param RETURN what to return from the Get function
 */
#define HAL_SIMDATAVALUE_STUB_CAPI(TYPE, NS, CAPINAME, RETURN)        \
  int32_t NS##_Register##CAPINAME##Callback(                          \
      int32_t index, HAL_NotifyCallback callback, void* param,        \
      HAL_Bool initialNotify) {                                       \
    return 0;                                                         \
  }                                                                   \
                                                                      \
  void NS##_Cancel##CAPINAME##Callback(int32_t index, int32_t uid) {} \
                                                                      \
  TYPE NS##_Get##CAPINAME(int32_t index) {                            \
    return RETURN;                                                    \
  }                                                                   \
                                                                      \
  void NS##_Set##CAPINAME(int32_t index, TYPE) {}

/**
 * Define a stub standard C API for simulation data (channel variant).
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      int32_t index, int32_t channel, HAL_NotifyCallback callback,
 *      void* param, HAL_Bool initialNotify)
 * - void NS_CancelCAPINAMECallback(int32_t index, int32_t channel, int32_t uid)
 * - TYPE NS_GetCAPINAME(int32_t index, int32_t channel)
 * - void NS_SetCAPINAME(int32_t index, int32_t channel, TYPE value)
 *
 * @param TYPE the underlying value type (e.g. double)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param RETURN what to return from the Get function
 */
#define HAL_SIMDATAVALUE_STUB_CAPI_CHANNEL(TYPE, NS, CAPINAME, RETURN) \
  int32_t NS##_Register##CAPINAME##Callback(                           \
      int32_t index, int32_t channel, HAL_NotifyCallback callback,     \
      void* param, HAL_Bool initialNotify) {                           \
    return 0;                                                          \
  }                                                                    \
                                                                       \
  void NS##_Cancel##CAPINAME##Callback(int32_t index, int32_t channel, \
                                       int32_t uid) {}                 \
                                                                       \
  TYPE NS##_Get##CAPINAME(int32_t index, int32_t channel) {            \
    return RETURN;                                                     \
  }                                                                    \
                                                                       \
  void NS##_Set##CAPINAME(int32_t index, int32_t channel, TYPE) {}

/**
 * Define a stub standard C API for simulation data (no index variant).
 *
 * Functions defined:
 * - int32 NS_RegisterCAPINAMECallback(
 *      HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify)
 * - void NS_CancelCAPINAMECallback(int32_t uid)
 * - TYPE NS_GetCAPINAME(void)
 * - void NS_SetCAPINAME(TYPE value)
 *
 * @param TYPE the underlying value type (e.g. double)
 * @param NS the "namespace" (e.g. HALSIM)
 * @param CAPINAME the C API name (usually first letter capitalized)
 * @param RETURN what to return from the Get function
 */
#define HAL_SIMDATAVALUE_STUB_CAPI_NOINDEX(TYPE, NS, CAPINAME, RETURN)    \
  int32_t NS##_Register##CAPINAME##Callback(                              \
      HAL_NotifyCallback callback, void* param, HAL_Bool initialNotify) { \
    return 0;                                                             \
  }                                                                       \
                                                                          \
  void NS##_Cancel##CAPINAME##Callback(int32_t uid) {}                    \
                                                                          \
  TYPE NS##_Get##CAPINAME(void) {                                         \
    return RETURN;                                                        \
  }                                                                       \
                                                                          \
  void NS##_Set##CAPINAME(TYPE) {}

}  // namespace wpi::hal
