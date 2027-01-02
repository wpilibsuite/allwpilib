// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string_view>
#include <vector>

#include "wpi/util/mpack.h"

namespace wpi::limelight::sim::detail {

/** MessagePack writer backed by wpiutil's mpack library. */
class MsgPackWriter {
 public:
  MsgPackWriter() {
    mpack::mpack_writer_init_growable(&m_writer, &m_data, &m_size);
  }

  MsgPackWriter(const MsgPackWriter&) = delete;
  MsgPackWriter& operator=(const MsgPackWriter&) = delete;

  ~MsgPackWriter() {
    if (!m_finished) {
      mpack::mpack_writer_destroy(&m_writer);
    }
    std::free(m_data);
  }

  std::vector<uint8_t> Finish() {
    if (!m_finished) {
      m_finished = true;
      if (mpack::mpack_writer_destroy(&m_writer) != mpack::mpack_ok) {
        std::free(m_data);
        m_data = nullptr;
        m_size = 0;
        return {};
      }
    }
    std::vector<uint8_t> bytes;
    if (m_data != nullptr && m_size > 0) {
      bytes.assign(reinterpret_cast<const uint8_t*>(m_data),
                   reinterpret_cast<const uint8_t*>(m_data) + m_size);
    }
    std::free(m_data);
    m_data = nullptr;
    m_size = 0;
    return bytes;
  }

  void StartMap(size_t size) {
    mpack::mpack_start_map(&m_writer, static_cast<uint32_t>(size));
  }

  void FinishMap() { mpack::mpack_finish_map(&m_writer); }

  void StartArray(size_t size) {
    mpack::mpack_start_array(&m_writer, static_cast<uint32_t>(size));
  }

  void FinishArray() { mpack::mpack_finish_array(&m_writer); }

  void String(std::string_view value) {
    mpack::mpack_write_str(&m_writer, value.empty() ? "" : value.data(),
                           static_cast<uint32_t>(value.size()));
  }

  void Bool(bool value) { mpack::mpack_write_bool(&m_writer, value); }

  void Integer(int64_t value) { mpack::mpack_write_i64(&m_writer, value); }

  void Real(double value) { mpack::mpack_write_double(&m_writer, value); }

  void Doubles(std::span<const double> values) {
    StartArray(values.size());
    for (double v : values) {
      Real(v);
    }
    FinishArray();
  }

  void Entry(std::string_view key, std::string_view value) {
    String(key);
    String(value);
  }

  void Entry(std::string_view key, const char* value) {
    Entry(key, std::string_view{value != nullptr ? value : ""});
  }

  void Entry(std::string_view key, double value) {
    String(key);
    Real(value);
  }

  void Entry(std::string_view key, int64_t value) {
    String(key);
    Integer(value);
  }

  void Entry(std::string_view key, bool value) {
    String(key);
    Bool(value);
  }

  void Entry(std::string_view key, std::span<const double> values) {
    String(key);
    Doubles(values);
  }

 private:
  mpack::mpack_writer_t m_writer{};
  char* m_data = nullptr;
  size_t m_size = 0;
  bool m_finished = false;
};

}  // namespace wpi::limelight::sim::detail
