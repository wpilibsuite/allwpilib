// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "wpi/util/json.hpp"

namespace wpi::limelight::sim::detail {

using JsonValue = wpi::util::json;
using JsonArray = wpi::util::json::array_t;
using JsonObject = wpi::util::json::object_t;

inline JsonValue ParseJson(std::string_view text) {
  auto parsed = wpi::util::json::parse(text);
  if (!parsed) {
    throw std::invalid_argument(std::string{"JSON: "} + parsed.error());
  }
  return std::move(*parsed);
}

inline const JsonValue* JsonFind(const JsonObject& obj, std::string_view key) {
  auto it = obj.find(key);
  return it == obj.end() ? nullptr : &it->second;
}

inline double JsonNumber(const JsonObject& obj, std::string_view key,
                         double fallback) {
  const JsonValue* v = JsonFind(obj, key);
  return (v != nullptr && v->is_number()) ? v->get_number() : fallback;
}

inline int SafeInt(double v, int fallback = -1) {
  if (!std::isfinite(v) || v < std::numeric_limits<int>::min() ||
      v > std::numeric_limits<int>::max()) {
    return fallback;
  }
  return static_cast<int>(v);
}

inline int JsonInt(const JsonObject& obj, std::string_view key, int fallback) {
  return SafeInt(JsonNumber(obj, key, static_cast<double>(fallback)), fallback);
}

inline std::string JsonString(const JsonObject& obj, std::string_view key,
                              std::string_view fallback) {
  const JsonValue* v = JsonFind(obj, key);
  return (v != nullptr && v->is_string()) ? v->get_string()
                                          : std::string{fallback};
}

inline std::vector<double> JsonNumbers(const JsonObject& obj,
                                       std::string_view key) {
  const JsonValue* v = JsonFind(obj, key);
  if (v == nullptr || !v->is_array()) {
    return {};
  }
  const JsonArray& arr = v->get_array();
  std::vector<double> out;
  out.reserve(arr.size());
  for (const JsonValue& elem : arr) {
    out.push_back(elem.is_number() ? elem.get_number() : 0.0);
  }
  return out;
}

}  // namespace wpi::limelight::sim::detail
