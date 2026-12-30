// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "CsvExport.hpp"

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include <upb/mem/arena.h>
#include <upb/message/array.h>
#include <upb/message/map.h>
#include <upb/message/message.h>
#include <upb/reflection/def.h>
#include <upb/reflection/message.h>
#include <upb/wire/decode.h>

#include "CsvTable.hpp"
#include "wpi/datalog/DataLogReaderThread.hpp"
#include "wpi/util/Base64.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/fmt/raw_ostream.hpp"
#include "wpi/util/json.hpp"
#include "wpi/util/print.hpp"
#include "wpi/util/raw_ostream.hpp"
#include "wpi/util/struct/DynamicStruct.hpp"

namespace dlt {
namespace {
using wpi::util::json;

struct CsvColumns {
  size_t first = 0;
  CsvFields fields;
  bool hasPlainValues = false;
};

struct CsvEntry {
  std::string_view name;
  std::string_view type;
  CsvColumns* columns;
  const wpi::util::StructDescriptor* structDesc = nullptr;
  const upb_MessageDef* messageDef = nullptr;
  size_t largestStructSample = 0;
};

using ColumnMap = std::unordered_map<std::string_view, CsvColumns>;

template <typename T>
json FloatToJson(T value) {
  if (std::isfinite(value)) {
    return value;
  }
  if (std::isnan(value)) {
    return "NaN";
  }
  return value < 0 ? "-Infinity" : "Infinity";
}

template <typename T>
json IntegerToJson(const wpi::util::StructFieldDescriptor& field, T value) {
  for (const auto& [name, number] : field.GetEnumValues()) {
    if (std::cmp_equal(number, value)) {
      return name;
    }
  }
  return value;
}

template <typename F>
json ArrayToJson(size_t size, F getElement) {
  json::array_t array;
  array.reserve(size);
  for (size_t i = 0; i < size; ++i) {
    array.emplace_back(getElement(i));
  }
  return json{std::move(array)};
}

json StructToJson(const wpi::util::DynamicStruct& value) {
  using enum wpi::util::StructFieldType;
  auto result = json::object();
  for (const auto& field : value.GetDescriptor()->GetFields()) {
    auto& out = result[field.GetName()];
    if (field.GetType() == CHAR) {
      out = value.GetStringField(&field);
      continue;
    }
    auto getElement = [&](size_t i) -> json {
      switch (field.GetType()) {
        case BOOL:
          return value.GetBoolField(&field, i);
        case FLOAT:
          return FloatToJson(value.GetFloatField(&field, i));
        case DOUBLE:
          return FloatToJson(value.GetDoubleField(&field, i));
        case STRUCT:
          return StructToJson(value.GetStructField(&field, i));
        default:
          if (field.IsUint()) {
            return IntegerToJson(field, value.GetUintField(&field, i));
          }
          return IntegerToJson(field, value.GetIntField(&field, i));
      }
    };
    out = field.IsArray() ? ArrayToJson(field.GetArraySize(), getElement)
                          : getElement(0);
  }
  return result;
}

std::optional<json> DecodeStruct(const wpi::util::StructDescriptor* desc,
                                 bool array, std::span<const uint8_t> data) {
  if (!desc->IsValid()) {
    return std::nullopt;
  }
  size_t size = desc->GetSize();
  if (!array) {
    if (data.size() != size) {
      return std::nullopt;
    }
    return StructToJson({desc, data});
  }
  if (size == 0 || data.size() % size != 0) {
    return std::nullopt;
  }
  return ArrayToJson(data.size() / size, [&](size_t i) {
    return StructToJson({desc, data.subspan(i * size, size)});
  });
}

json MessageToJson(const upb_MessageDef* def, const upb_Message* message);

json ProtobufValueToJson(const upb_FieldDef* field, upb_MessageValue value) {
  switch (upb_FieldDef_CType(field)) {
    case kUpb_CType_Bool:
      return value.bool_val;
    case kUpb_CType_Int32:
      return value.int32_val;
    case kUpb_CType_UInt32:
      return value.uint32_val;
    case kUpb_CType_Int64:
      return value.int64_val;
    case kUpb_CType_UInt64:
      return value.uint64_val;
    case kUpb_CType_Float:
      return FloatToJson(value.float_val);
    case kUpb_CType_Double:
      return FloatToJson(value.double_val);
    case kUpb_CType_String:
      return std::string_view{value.str_val.data, value.str_val.size};
    case kUpb_CType_Bytes:
      return wpi::util::Base64Encode(
          std::string_view{value.str_val.data, value.str_val.size});
    case kUpb_CType_Enum:
      if (auto* item = upb_EnumDef_FindValueByNumber(
              upb_FieldDef_EnumSubDef(field), value.int32_val)) {
        return upb_EnumValueDef_Name(item);
      }
      return value.int32_val;
    case kUpb_CType_Message:
      return MessageToJson(upb_FieldDef_MessageSubDef(field), value.msg_val);
  }
  return nullptr;
}

json MapToJson(const upb_MessageDef* entry, const upb_Map* map) {
  auto result = json::object();
  if (!map) {
    return result;
  }
  auto* keyDef =
      upb_MessageDef_FindFieldByNumber(entry, kUpb_MapEntry_KeyFieldNumber);
  auto* valueDef =
      upb_MessageDef_FindFieldByNumber(entry, kUpb_MapEntry_ValueFieldNumber);
  size_t iter = kUpb_Map_Begin;
  upb_MessageValue key, item;
  while (upb_Map_Next(map, &key, &item, &iter)) {
    auto k = ProtobufValueToJson(keyDef, key);
    result[k.is_string() ? k.get_string() : k.to_string()] =
        ProtobufValueToJson(valueDef, item);
  }
  return result;
}

json MessageToJson(const upb_MessageDef* def, const upb_Message* message) {
  auto result = json::object();
  for (int i = 0; i < upb_MessageDef_FieldCount(def); ++i) {
    auto* field = upb_MessageDef_Field(def, i);
    if (upb_FieldDef_HasPresence(field) &&
        !upb_Message_HasFieldByDef(message, field)) {
      continue;
    }
    auto& out = result[upb_FieldDef_Name(field)];
    auto value = upb_Message_GetFieldByDef(message, field);
    // Maps are repeated fields with a distinct in-memory representation.
    if (upb_FieldDef_IsMap(field)) {
      out = MapToJson(upb_FieldDef_MessageSubDef(field), value.map_val);
    } else if (upb_FieldDef_IsRepeated(field)) {
      auto* array = value.array_val;
      out = ArrayToJson(array ? upb_Array_Size(array) : 0, [&](size_t j) {
        return ProtobufValueToJson(field, upb_Array_Get(array, j));
      });
    } else {
      out = ProtobufValueToJson(field, value);
    }
  }
  return result;
}

std::optional<json> DecodeProtobuf(const upb_MessageDef* def,
                                   std::span<const uint8_t> data) {
  // A log may contain millions of samples. Keep only this record's allocations.
  std::unique_ptr<upb_Arena, decltype(&upb_Arena_Free)> arena{upb_Arena_New(),
                                                              &upb_Arena_Free};
  if (!arena) {
    return std::nullopt;
  }
  auto* table = upb_MessageDef_MiniTable(def);
  auto* msg = upb_Message_New(table, arena.get());
  if (!msg ||
      upb_Decode(reinterpret_cast<const char*>(data.data()), data.size(), msg,
                 table, nullptr, kUpb_DecodeOption_CheckRequired,
                 arena.get()) != kUpb_DecodeStatus_Ok) {
    return std::nullopt;
  }
  return MessageToJson(def, msg);
}

void PrintEscapedCsvString(wpi::util::raw_ostream& os, std::string_view str) {
  auto s = str;
  while (!s.empty()) {
    std::string_view fragment;
    std::tie(fragment, s) = wpi::util::split(s, '"');
    os << fragment;
    if (!s.empty()) {
      os << '"' << '"';
    }
  }
  if (str.ends_with('"')) {
    os << '"' << '"';
  }
}

void PrintCsvString(wpi::util::raw_ostream& os, std::string_view str) {
  os << '"';
  PrintEscapedCsvString(os, str);
  os << '"';
}

std::optional<json> DecodeFields(const CsvEntry& entry,
                                 const wpi::log::DataLogRecord& record) {
  if (entry.structDesc) {
    return DecodeStruct(entry.structDesc, entry.type.ends_with("[]"),
                        record.GetRaw());
  }
  if (entry.messageDef) {
    return DecodeProtobuf(entry.messageDef, record.GetRaw());
  }
  return std::nullopt;
}

void ValueToCsv(wpi::util::raw_ostream& os, const CsvEntry& entry,
                const wpi::log::DataLogRecord& record) {
  if (entry.structDesc || entry.messageDef) {
    if (auto value = DecodeFields(entry, record)) {
      PrintCsvString(os, value->to_string());
      return;
    }
  } else if (entry.name == "systemTime" && entry.type == "int64") {
    int64_t val;
    if (record.GetInteger(&val)) {
      auto timeval =
          std::chrono::system_clock::time_point(std::chrono::microseconds(val));
      wpi::util::print(os, "{:%Y-%m-%d %H:%M:%OS}.{:06}", timeval,
                       val % 1000000);
      return;
    }
  } else if (entry.type == "double") {
    double val;
    if (record.GetDouble(&val)) {
      wpi::util::print(os, "{}", val);
      return;
    }
  } else if (entry.type == "int64" || entry.type == "int") {
    // support "int" for compatibility with old NT4 datalogs
    int64_t val;
    if (record.GetInteger(&val)) {
      wpi::util::print(os, "{}", val);
      return;
    }
  } else if (entry.type == "string" || entry.type == "json" ||
             entry.type == "structschema") {
    std::string_view val;
    record.GetString(&val);
    PrintCsvString(os, val);
    return;
  } else if (entry.type == "proto:FileDescriptorProto") {
    PrintCsvString(os, wpi::util::Base64Encode(record.GetRaw()));
    return;
  } else if (entry.type == "boolean") {
    bool val;
    if (record.GetBoolean(&val)) {
      wpi::util::print(os, "{}", val);
      return;
    }
  } else if (entry.type == "boolean[]") {
    std::vector<int> val;
    if (record.GetBooleanArray(&val)) {
      wpi::util::print(os, "{}", wpi::util::join(val, ";"));
      return;
    }
  } else if (entry.type == "double[]") {
    std::vector<double> val;
    if (record.GetDoubleArray(&val)) {
      wpi::util::print(os, "{}", wpi::util::join(val, ";"));
      return;
    }
  } else if (entry.type == "float[]") {
    std::vector<float> val;
    if (record.GetFloatArray(&val)) {
      wpi::util::print(os, "{}", wpi::util::join(val, ";"));
      return;
    }
  } else if (entry.type == "int64[]") {
    std::vector<int64_t> val;
    if (record.GetIntegerArray(&val)) {
      wpi::util::print(os, "{}", wpi::util::join(val, ";"));
      return;
    }
  } else if (entry.type == "string[]") {
    std::vector<std::string_view> val;
    if (record.GetStringArray(&val)) {
      os << '"';
      bool first = true;
      for (auto&& v : val) {
        if (!first) {
          os << ';';
        }
        first = false;
        PrintEscapedCsvString(os, v);
      }
      os << '"';
      return;
    }
  }
  wpi::util::print(os, "<invalid>");
}

template <typename F>
void ForEachSelectedRecord(wpi::log::DataLogReaderThread& log,
                           ColumnMap& columns, F callback,
                           const std::atomic_bool* cancel = nullptr) {
  std::unordered_map<int, CsvEntry> entries;
  for (auto&& record : log.GetReader()) {
    if (cancel && cancel->load(std::memory_order_relaxed)) {
      return;
    }
    if (record.IsStart()) {
      wpi::log::StartRecordData data;
      if (!record.GetStartData(&data)) {
        continue;
      }
      auto it = columns.find(data.name);
      if (it == columns.end()) {
        entries.erase(data.entry);
        continue;
      }
      // Resolve the type once per start record, using this file's schemas.
      CsvEntry entry{data.name, data.type, &it->second};
      if (auto name = wpi::util::remove_prefix(data.type, "struct:")) {
        entry.structDesc = log.GetStructDatabase().Find(
            wpi::util::remove_suffix(*name, "[]").value_or(*name));
      } else if (auto name = wpi::util::remove_prefix(data.type, "proto:")) {
        entry.messageDef =
            log.GetProtobufDatabase().Find(std::string{*name}.c_str());
      }
      entries.insert_or_assign(data.entry, entry);
    } else if (record.IsFinish()) {
      int entry;
      if (record.GetFinishEntry(&entry)) {
        entries.erase(entry);
      }
    } else if (!record.IsControl()) {
      auto it = entries.find(record.GetEntry());
      if (it == entries.end()) {
        continue;
      }
      callback(it->second, record);
    }
  }
}

void CollectFields(const json& value, CsvFieldPath& path, CsvFields& fields) {
  if (value.is_object()) {
    for (const auto& [name, child] : value.get_object()) {
      path.emplace_back(name);
      CollectFields(child, path, fields);
      path.pop_back();
    }
  } else if (value.is_array()) {
    size_t index = 0;
    for (const auto& child : value.get_array()) {
      path.emplace_back(index++);
      CollectFields(child, path, fields);
      path.pop_back();
    }
  } else {
    fields.insert(path);
  }
}

}  // namespace

CsvFieldMap DiscoverCsvFields(wpi::log::DataLogReaderThread& log,
                              const std::atomic_bool* cancel) {
  ColumnMap columns;
  // A name can be restarted with a different type, so inspect all starts.
  log.ForEachEntryName(
      [&](const auto& entry) { columns.try_emplace(entry.name); });
  if (columns.empty()) {
    return {};
  }

  // Optional fields, array lengths and map keys can change throughout a log.
  // Only the distinct paths need to survive this pass.
  CsvFieldPath path;
  ForEachSelectedRecord(
      log, columns,
      [&](CsvEntry& entry, const wpi::log::DataLogRecord& record) {
        auto& layout = *entry.columns;
        if (layout.hasPlainValues) {
          return;
        }
        if (!entry.structDesc && !entry.messageDef) {
          // An entry name can be restarted with a different type. Keep one
          // column if any of its samples require the ordinary CSV
          // representation.
          layout.hasPlainValues = true;
          layout.fields.clear();
          return;
        }
        // A struct has a fixed layout. Only a longer top-level array can add
        // columns after the first valid sample of this type.
        if (entry.structDesc && record.GetSize() <= entry.largestStructSample) {
          return;
        }
        if (auto value = DecodeFields(entry, record)) {
          CollectFields(*value, path, layout.fields);
          entry.largestStructSample = record.GetSize();
        }
      },
      cancel);
  CsvFieldMap result;
  for (auto& [name, layout] : columns) {
    if (cancel && cancel->load(std::memory_order_relaxed)) {
      return {};
    }
    if (!layout.fields.empty()) {
      result.emplace(name, std::move(layout.fields));
    }
  }
  return result;
}

std::string CsvFieldLabel(const CsvFieldPart& part) {
  if (auto* key = std::get_if<std::string>(&part)) {
    if (key->empty() || key->find_first_of(".[]") != std::string::npos) {
      return "[" + json{*key}.to_string() + "]";
    }
    return *key;
  }
  return std::format("[{}]", std::get<size_t>(part));
}

namespace {
std::string FieldName(std::string_view name, const CsvFieldPath& path) {
  std::string label{name};
  for (const auto& part : path) {
    auto component = CsvFieldLabel(part);
    if (!component.starts_with('[')) {
      label += '.';
    }
    label += component;
  }
  return label;
}

const json* GetField(const json& value, const CsvFieldPath& path) {
  auto* current = &value;
  for (const auto& part : path) {
    if (auto* key = std::get_if<std::string>(&part)) {
      current = current->lookup(*key);
      if (!current) {
        return nullptr;
      }
    } else {
      size_t index = std::get<size_t>(part);
      if (!current->is_array() || index >= current->get_array().size()) {
        return nullptr;
      }
      current = &current->get_array()[index];
    }
  }
  return current;
}

void AddTableSample(CsvTable& table, const CsvEntry& entry,
                    const wpi::log::DataLogRecord& record) {
  const auto& layout = *entry.columns;
  size_t column = layout.first;
  std::string cell;
  wpi::util::raw_string_ostream stream{cell};
  if (layout.fields.empty()) {
    ValueToCsv(stream, entry, record);
    table.Add(record.GetTimestamp(), column, cell);
    return;
  }

  auto value = DecodeFields(entry, record);
  for (const auto& path : layout.fields) {
    // Overwrite even missing fields so a shorter sample in the same fuzzy
    // timestamp group clears the previous sample's values.
    cell.clear();
    if (!value) {
      stream << "<invalid>";
    } else if (auto* field = GetField(*value, path)) {
      if (field->is_string()) {
        PrintCsvString(stream, field->get_string());
      } else if (!field->is_object() && !field->is_array()) {
        field->marshal(stream);
      }
    }
    table.Add(record.GetTimestamp(), column++, cell);
  }
}
}  // namespace

void ExportCsvFile(wpi::log::DataLogReaderThread& log,
                   wpi::util::raw_ostream& os,
                   std::span<const std::string_view> names, bool tableStyle,
                   int64_t timestampFuzziness, CsvFieldMap fields) {
  ColumnMap columns;
  for (auto name : names) {
    auto it = fields.find(name);
    if (!tableStyle || it == fields.end()) {
      columns.try_emplace(name);
    } else if (!it->second.empty()) {
      columns[name].fields = std::move(it->second);
    }
  }
  if (!tableStyle) {
    os << "Timestamp,Name,Value\n";
    ForEachSelectedRecord(
        log, columns,
        [&](const CsvEntry& entry, const wpi::log::DataLogRecord& record) {
          wpi::util::print(os, "{},", record.GetTimestamp() / 1'000'000'000.0);
          PrintCsvString(os, entry.name);
          os << ',';
          ValueToCsv(os, entry, record);
          os << '\n';
        });
    return;
  }

  std::unordered_set<std::string> headers;
  if (!fields.empty()) {
    // Reserve original names so generated columns cannot shadow other entries.
    for (auto& [name, layout] : columns) {
      headers.emplace(name);
    }
  }

  size_t count = 0;
  os << "Timestamp";
  for (auto name : names) {
    auto it = columns.find(name);
    if (it == columns.end()) {
      continue;
    }
    auto& layout = it->second;
    layout.first = count;
    if (layout.fields.empty()) {
      os << ',';
      PrintCsvString(os, name);
      ++count;
      continue;
    }
    for (const auto& path : layout.fields) {
      auto base = FieldName(name, path);
      auto label = base;
      for (int i = 2; !headers.insert(label).second; ++i) {
        label = std::format("{} ({})", base, i);
      }
      os << ',';
      PrintCsvString(os, label);
      ++count;
    }
  }
  os << '\n';

  CsvTable table{os, count, timestampFuzziness};
  ForEachSelectedRecord(
      log, columns,
      [&](const CsvEntry& entry, const wpi::log::DataLogRecord& record) {
        AddTableSample(table, entry, record);
      });
  table.Flush();
}

}  // namespace dlt
