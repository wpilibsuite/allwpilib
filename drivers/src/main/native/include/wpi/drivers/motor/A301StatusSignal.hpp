// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <functional>
#include <type_traits>
#include <utility>

#include "wpi/drivers/motor/A301Error.hpp"

namespace wpi {

/** A value read from an A301 periodic status frame. */
template <typename T>
class A301StatusSignal {
 public:
  /**
   * Constructs an A301 status signal.
   *
   * @param value most recently received value
   * @param status HAL status associated with the read
   * @param timestamp CAN frame timestamp in nanoseconds
   */
  A301StatusSignal(T value, int32_t status, int64_t timestamp)
      : m_value{std::move(value)}, m_status{status}, m_timestamp{timestamp} {}

  /**
   * Returns the most recently received value.
   *
   * @return most recently received value
   */
  T Get() const { return m_value; }

  /**
   * Returns the value when valid, or the supplied default value otherwise.
   *
   * @param defaultValue value to return when this signal is invalid
   * @return received value or @p defaultValue
   */
  T Get(T defaultValue) const {
    return IsValid() ? m_value : std::move(defaultValue);
  }

  /**
   * Returns whether the value was read without an error.
   *
   * @return true when the value is valid
   */
  bool IsValid() const { return GetError() == A301Error::SUCCESS; }

  /**
   * Returns the REVLib-compatible error associated with the read.
   *
   * @return signal error
   */
  A301Error GetError() const {
    return detail::A301ErrorFromHalStatus(m_status);
  }

  /**
   * Returns the underlying HAL status.
   *
   * @return zero on success, or a HAL error code
   */
  int32_t GetStatus() const { return m_status; }

  /**
   * Returns the CAN frame timestamp in nanoseconds.
   *
   * @return frame timestamp in nanoseconds
   */
  int64_t GetTimestamp() const { return m_timestamp; }

  /**
   * Maps the value while retaining its status and timestamp.
   *
   * @tparam F mapper function type
   * @param mapper function that maps the current value
   * @return mapped signal with the same status and timestamp
   */
  template <typename F>
  auto Map(F&& mapper) const {
    // A member projection can return a reference into a temporary frame.
    using U = std::remove_cvref_t<std::invoke_result_t<F, const T&>>;
    return A301StatusSignal<U>{std::invoke(std::forward<F>(mapper), m_value),
                               m_status, m_timestamp};
  }

 private:
  T m_value{};
  int32_t m_status{};
  int64_t m_timestamp{};
};

}  // namespace wpi
