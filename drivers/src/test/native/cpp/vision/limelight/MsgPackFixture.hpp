// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

// Test-only MessagePack encoder mirroring the Java MsgPackFixture: builds
// envelopes with the same encodings the camera produces (fixstr/str8/str16,
// fixint or int64, float64, fixarray/array16, fixmap/map16, bin8/bin16).

#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace msgpack_fixture {

class Value;

using Map = std::vector<std::pair<std::string, Value>>;
using List = std::vector<Value>;
using Binary = std::vector<uint8_t>;

class Value {
 public:
  Value() : m_value{nullptr} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(std::nullptr_t) : m_value{nullptr} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(bool value) : m_value{value} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(int value) : m_value{static_cast<int64_t>(value)} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(int64_t value) : m_value{value} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(double value) : m_value{value} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(const char* value) : m_value{std::string{value}} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(std::string value) : m_value{std::move(value)} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(Binary value) : m_value{std::move(value)} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(List value) : m_value{std::move(value)} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(Map value) : m_value{std::move(value)} {}
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(std::vector<double> values) {
    List list;
    for (double value : values) {
      list.emplace_back(value);
    }
    m_value = std::move(list);
  }
  // NOLINTNEXTLINE(google-explicit-constructor,runtime/explicit)
  Value(std::vector<int64_t> values) {
    List list;
    for (int64_t value : values) {
      list.emplace_back(value);
    }
    m_value = std::move(list);
  }

  const std::variant<std::nullptr_t, bool, int64_t, double, std::string, Binary,
                     List, Map>&
  Get() const {
    return m_value;
  }

 private:
  std::variant<std::nullptr_t, bool, int64_t, double, std::string, Binary, List,
               Map>
      m_value;
};

namespace detail {

inline void WriteByte(std::vector<uint8_t>& out, int byte) {
  out.push_back(static_cast<uint8_t>(byte));
}

inline void WriteU16(std::vector<uint8_t>& out, uint16_t value) {
  WriteByte(out, (value >> 8) & 0xFF);
  WriteByte(out, value & 0xFF);
}

inline void WriteU64(std::vector<uint8_t>& out, uint64_t value) {
  for (int shift = 56; shift >= 0; shift -= 8) {
    WriteByte(out, static_cast<int>((value >> shift) & 0xFF));
  }
}

inline void WriteInteger(std::vector<uint8_t>& out, int64_t value) {
  if (value >= 0 && value <= 127) {
    WriteByte(out, static_cast<int>(value));
  } else if (value >= -32 && value < 0) {
    WriteByte(out, static_cast<int>(value & 0xFF));
  } else {
    WriteByte(out, 0xD3);
    WriteU64(out, static_cast<uint64_t>(value));
  }
}

inline void WriteString(std::vector<uint8_t>& out, std::string_view value) {
  if (value.size() < 32) {
    WriteByte(out, 0xA0 | static_cast<int>(value.size()));
  } else if (value.size() <= 0xFF) {
    WriteByte(out, 0xD9);
    WriteByte(out, static_cast<int>(value.size()));
  } else {
    WriteByte(out, 0xDA);
    WriteU16(out, static_cast<uint16_t>(value.size()));
  }
  out.insert(out.end(), value.begin(), value.end());
}

inline void WriteBinary(std::vector<uint8_t>& out, const Binary& value) {
  if (value.size() <= 0xFF) {
    WriteByte(out, 0xC4);
    WriteByte(out, static_cast<int>(value.size()));
  } else {
    WriteByte(out, 0xC5);
    WriteU16(out, static_cast<uint16_t>(value.size()));
  }
  out.insert(out.end(), value.begin(), value.end());
}

inline void WriteArrayHeader(std::vector<uint8_t>& out, size_t size) {
  if (size < 16) {
    WriteByte(out, 0x90 | static_cast<int>(size));
  } else {
    WriteByte(out, 0xDC);
    WriteU16(out, static_cast<uint16_t>(size));
  }
}

inline void WriteMapHeader(std::vector<uint8_t>& out, size_t size) {
  if (size < 16) {
    WriteByte(out, 0x80 | static_cast<int>(size));
  } else {
    WriteByte(out, 0xDE);
    WriteU16(out, static_cast<uint16_t>(size));
  }
}

inline void Write(std::vector<uint8_t>& out, const Value& value) {
  std::visit(
      [&out](const auto& inner) {
        using T = std::decay_t<decltype(inner)>;
        if constexpr (std::is_same_v<T, std::nullptr_t>) {
          WriteByte(out, 0xC0);
        } else if constexpr (std::is_same_v<T, bool>) {
          WriteByte(out, inner ? 0xC3 : 0xC2);
        } else if constexpr (std::is_same_v<T, int64_t>) {
          WriteInteger(out, inner);
        } else if constexpr (std::is_same_v<T, double>) {
          uint64_t bits;
          static_assert(sizeof(bits) == sizeof(inner));
          std::memcpy(&bits, &inner, sizeof(bits));
          WriteByte(out, 0xCB);
          WriteU64(out, bits);
        } else if constexpr (std::is_same_v<T, std::string>) {
          WriteString(out, inner);
        } else if constexpr (std::is_same_v<T, Binary>) {
          WriteBinary(out, inner);
        } else if constexpr (std::is_same_v<T, List>) {
          WriteArrayHeader(out, inner.size());
          for (const Value& item : inner) {
            Write(out, item);
          }
        } else if constexpr (std::is_same_v<T, Map>) {
          WriteMapHeader(out, inner.size());
          for (const auto& [key, item] : inner) {
            WriteString(out, key);
            Write(out, item);
          }
        }
      },
      value.Get());
}

}  // namespace detail

inline std::vector<uint8_t> Encode(const Value& value) {
  std::vector<uint8_t> out;
  detail::Write(out, value);
  return out;
}

inline Map MakeMap(
    std::initializer_list<std::pair<std::string, Value>> entries) {
  return Map{entries};
}

inline List MakeList(std::initializer_list<Value> values) {
  return List{values};
}

inline std::vector<double> Doubles(std::initializer_list<double> values) {
  return std::vector<double>{values};
}

}  // namespace msgpack_fixture
