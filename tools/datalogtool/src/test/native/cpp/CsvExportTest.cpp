// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "CsvExport.hpp"

#include <stdint.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/datalog/DataLogReaderThread.hpp"
#include "wpi/datalog/DataLogWriter.hpp"
#include "wpi/util/Base64.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/json.hpp"
#include "wpi/util/raw_ostream.hpp"

namespace {
using wpi::util::json;

class CsvExportTest {
 protected:
  std::vector<uint8_t> bytes;
  wpi::log::DataLogWriter writer{
      std::make_unique<wpi::util::raw_uvector_ostream>(bytes)};

  void AddDescriptor(std::string_view name, std::string_view base64) {
    std::vector<uint8_t> data;
    wpi::util::Base64Decode(base64, &data);
    writer.AddSchema(name, "proto:FileDescriptorProto", data, 1);
  }

  std::unique_ptr<wpi::log::DataLogReaderThread> ReadLog() {
    writer.Flush();
    auto reader =
        std::make_unique<wpi::log::DataLogReaderThread>(wpi::log::DataLogReader{
            wpi::util::MemoryBuffer::GetMemBufferCopy(bytes, "test")});
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (!reader->IsDone() && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    REQUIRE(reader->IsDone());
    return reader;
  }

  std::string Export(std::initializer_list<std::string_view> names,
                     bool table = false, bool expandFields = false,
                     int64_t timestampFuzziness = 0,
                     std::function<void(dlt::CsvFieldMap&)> select = {}) {
    auto reader = ReadLog();
    std::string csv;
    wpi::util::raw_string_ostream os{csv};
    dlt::CsvFieldMap fields;
    if (expandFields) {
      for (auto& [name, entry] : dlt::DiscoverCsvFields(*reader)) {
        if (!entry.hasPlainValues) {
          fields.emplace(name, std::move(entry.paths));
        }
      }
      if (select) {
        select(fields);
      }
    }
    dlt::ExportCsvFile(*reader, os, names, table, timestampFuzziness,
                       std::move(fields));
    return csv;
  }
};

// Parse a quoted cell without relying on JSON object key order.
json ReadJson(std::string_view cell) {
  REQUIRE(cell.starts_with('"'));
  cell.remove_prefix(1);
  std::string text;
  while (!cell.empty()) {
    char c = cell.front();
    cell.remove_prefix(1);
    if (c == '"') {
      if (cell == "\n") {
        return json::parse_or_throw(text);
      }
      REQUIRE(cell.starts_with('"'));
      cell.remove_prefix(1);
    }
    text += c;
  }
  FAIL("Unterminated CSV cell");
}
}  // namespace

TEST_CASE_METHOD(CsvExportTest,
                 "CSV exports nested structures in a single cell",
                 "[datalogtool]") {
  int entry = writer.Start("sensor", "struct:Sensor", {}, 1);
  const uint8_t data[] = {0x0f, 0x02, 1, 2, 'a', ',', '"', '\n', 0, 1};
  writer.AppendRaw(entry, data, 1'000'000'000);
  // Schemas may arrive after the data, and need not be selected for export.
  writer.AddSchema("struct:Sensor", "structschema",
                   "Reading samples[2]; uint8 ids[2]; char name[5]; "
                   "enum {Idle=0, Running=1} uint8 mode");
  int schema = writer.Start("NT:/.schema/struct:Reading", "structschema");
  writer.AppendString(schema, "int8 value:3; bool enabled:1", 1);

  auto csv = Export({"sensor"});
  constexpr std::string_view PREFIX = "Timestamp,Name,Value\n1,\"sensor\",";
  REQUIRE(csv.starts_with(PREFIX));
  CHECK(ReadJson(std::string_view{csv}.substr(PREFIX.size())) ==
        json::parse_or_throw(R"({
          "samples":[{"value":-1,"enabled":true},{"value":2,"enabled":false}],
          "ids":[1,2],"name":"a,\"\n","mode":"Running"
        })"));
  CHECK(Export({"sensor"}, false, true) == csv);
  CHECK(Export({"sensor"}, true, true) ==
        "Timestamp,\"sensor.ids[0]\",\"sensor.ids[1]\",\"sensor.mode\","
        "\"sensor.name\",\"sensor.samples[0].enabled\",\"sensor.samples[0]."
        "value\","
        "\"sensor.samples[1].enabled\",\"sensor.samples[1].value\"\n"
        "1,1,2,\"Running\",\"a,\"\"\n\",true,-1,false,2\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "CSV table preserves struct arrays and empty arrays",
                 "[datalogtool]") {
  writer.AddSchema("struct:Reading", "structschema", "int16 value");
  int entry = writer.Start("samples", "struct:Reading[]");
  int count = writer.Start("count", "int64");
  const uint8_t data[] = {0xff, 0xff, 2, 0};
  writer.AppendRaw(entry, data, 1'000'000'000);
  writer.AppendInteger(count, 2, 1'000'000'000);
  writer.AppendRaw(entry, std::span<const uint8_t>{}, 2'000'000'000);
  CHECK(Export({"count", "samples"}, true) ==
        "Timestamp,\"count\",\"samples\"\n"
        "1,2,\"[{\"\"value\"\":-1},{\"\"value\"\":2}]\"\n"
        "2,,\"[]\"\n");
  CHECK(Export({"count", "samples"}, true, true) ==
        "Timestamp,\"count\",\"samples[0].value\",\"samples[1].value\"\n"
        "1,2,-1,2\n2,,,\n");
}

TEST_CASE_METHOD(CsvExportTest, "CSV field discovery can be canceled",
                 "[datalogtool]") {
  writer.AddSchema("struct:Reading", "structschema", "double value");
  int entry = writer.Start("reading", "struct:Reading");
  writer.AppendDouble(entry, 1.5, 1'000'000'000);
  auto reader = ReadLog();
  std::atomic_bool cancel{false};
  CHECK(dlt::DiscoverCsvFields(*reader, &cancel).contains("reading"));
  cancel = true;
  CHECK(dlt::DiscoverCsvFields(*reader, &cancel).empty());
  CHECK(dlt::DiscoverCsvFields(*reader).contains("reading"));
}

TEST_CASE_METHOD(CsvExportTest, "Expanded tables export only selected fields",
                 "[datalogtool]") {
  writer.AddSchema("struct:Point", "structschema", "uint8 x; uint8 y");
  int points = writer.Start("points", "struct:Point[]");
  int count = writer.Start("count", "int64");
  const uint8_t samples[] = {1, 2, 3, 4};
  writer.AppendRaw(points, samples, 1'000'000'000);
  writer.AppendInteger(count, 2, 2'000'000'000);
  CHECK(
      Export({"points", "count"}, true, true, 0, [](dlt::CsvFieldMap& fields) {
        auto& paths = fields.at("points");
        REQUIRE(paths.size() == 4);
        std::erase_if(paths, [](const auto& path) {
          return path != dlt::CsvFieldPath{size_t{1}, "y"};
        });
      }) == "Timestamp,\"points[1].y\",\"count\"\n1,4,\n2,,2\n");
  CHECK(Export({"points", "count"}, true, true, 0,
               [](dlt::CsvFieldMap& fields) { fields.at("points").clear(); }) ==
        "Timestamp,\"count\"\n2,2\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "Field selection skips plain samples of a restarted entry",
                 "[datalogtool]") {
  writer.AddSchema("struct:Point", "structschema", "uint8 x; uint8 y");
  int plain = writer.Start("point", "string");
  writer.AppendString(plain, "other data", 1'000'000'000);
  writer.Finish(plain);
  const uint8_t point[] = {10, 12};
  writer.AppendRaw(writer.Start("point", "struct:Point"), point, 2'000'000'000);

  auto reader = ReadLog();
  auto fields = dlt::DiscoverCsvFields(*reader);
  REQUIRE(fields.contains("point"));
  CHECK(fields.at("point").hasPlainValues);
  CHECK(fields.at("point").paths == dlt::CsvFields{{"x"}, {"y"}});
  CHECK(Export({"point"}, true, true, 0, [](dlt::CsvFieldMap& selected) {
          selected["point"] = {{"x"}};
        }) == "Timestamp,\"point.x\"\n2,10\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "Expanded tables use the last complete sample within a row",
                 "[datalogtool]") {
  writer.AddSchema("struct:Reading", "structschema", "uint8 value");
  int samples = writer.Start("samples", "struct:Reading[]");
  int count = writer.Start("count", "int64");
  const uint8_t one[] = {1};
  const uint8_t two[] = {2, 3};
  writer.AppendRaw(samples, one, 1'000'000'000);
  writer.AppendRaw(samples, two, 2'000'000'000);
  writer.AppendInteger(count, 1, 2'000'100'000);
  writer.AppendRaw(samples, one, 2'000'200'000);
  writer.AppendRaw(samples, two, 3'000'000'000);
  CHECK(Export({"samples", "count"}, true, true, 200'000) ==
        "Timestamp,\"samples[0].value\",\"samples[1].value\",\"count\"\n"
        "1,1,,\n2,1,,1\n3,2,3,\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "Expanded tables keep entries without any decodable fields",
                 "[datalogtool]") {
  writer.AddSchema("struct:Reading", "structschema", "int16 value");
  int samples = writer.Start("samples", "struct:Reading[]");
  int unknown = writer.Start("unknown", "proto:Missing");
  writer.AppendRaw(samples, std::span<const uint8_t>{}, 1'000'000'000);
  writer.AppendRaw(unknown, std::span<const uint8_t>{}, 1'000'000'000);
  CHECK(Export({"samples", "unknown"}, true, true) ==
        "Timestamp,\"samples\",\"unknown\"\n1,\"[]\",<invalid>\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "Expanded fields are distinct from selected entry names",
                 "[datalogtool]") {
  writer.AddSchema("struct:Point", "structschema", "uint8 x");
  int point = writer.Start("point", "struct:Point");
  int x = writer.Start("point.x", "int64");
  const uint8_t data[] = {9};
  writer.AppendRaw(point, data, 1'000'000'000);
  writer.AppendInteger(x, 3, 1'000'000'000);
  CHECK(Export({"point", "point.x"}, true, true) ==
        "Timestamp,\"point.x (2)\",\"point.x\"\n1,9,3\n");
  CHECK(Export({"point"}, true, true) == "Timestamp,\"point.x\"\n1,9\n");
}

TEST_CASE_METHOD(CsvExportTest, "CSV decodes repeated Scheduler commands",
                 "[datalogtool]") {
  // Minimal FileDescriptorProtos for the fields used in this example.
  // ProtobufScheduler imports ProtobufCommand and has a repeated
  // ProtobufCommand running_commands = 2.
  AddDescriptor("proto:scheduler.proto",
                "Cg9zY2hlZHVsZXIucHJvdG8SCXdwaS5wcm90bxoNY29tbWFuZC5wcm90byJJ"
                "ChFQcm90b2J1ZlNjaGVkdWxlchI0ChBydW5uaW5nX2NvbW1hbmRzGAIgAygL"
                "Mhoud3BpLnByb3RvLlByb3RvYnVmQ29tbWFuZGIGcHJvdG8z");
  // ProtobufCommand has optional uint32 parent_id = 2 and string name = 3.
  AddDescriptor("proto:command.proto",
                "Cg1jb21tYW5kLnByb3RvEgl3cGkucHJvdG8iMgoPUHJvdG9idWZDb21tYW5k"
                "EgwKBG5hbWUYAyABKAkSEQoJcGFyZW50X2lkGAIgASgNYgZwcm90bzI=");
  int entry = writer.Start("Scheduler", "proto:wpi.proto.ProtobufScheduler");
  const uint8_t commands[] = {0x12, 7,    0x1a, 5,    'D', 'r', 'i', 'v',
                              'e',  0x12, 5,    0x1a, 3,   'A', 'i', 'm'};
  writer.AppendRaw(entry, commands, 1'000'000'000);
  const uint8_t bad[] = {0x12, 5};
  writer.AppendRaw(entry, bad, 2'000'000'000);
  writer.AppendRaw(entry, std::span<const uint8_t>{}, 3'000'000'000);

  const std::string VALUE =
      R"("{""running_commands"":[{""name"":""Drive""},{""name"":""Aim""}]}")";
  CHECK(Export({"Scheduler"}) ==
        "Timestamp,Name,Value\n1,\"Scheduler\"," + VALUE +
            "\n2,\"Scheduler\",<invalid>\n3,\"Scheduler\","
            "\"{\"\"running_commands\"\":[]}\"\n");
  CHECK(Export({"Scheduler"}, true) ==
        "Timestamp,\"Scheduler\"\n1," + VALUE +
            "\n2,<invalid>\n3,\"{\"\"running_commands\"\":[]}\"\n");

  // The parent ID first appears in the last sample. An explicitly empty
  // string must remain distinguishable from an absent field.
  const uint8_t child[] = {0x12, 4, 0x10, 7, 0x1a, 0};
  writer.AppendRaw(entry, child, 4'000'000'000);
  CHECK(Export({"Scheduler"}, true, true) ==
        "Timestamp,\"Scheduler.running_commands[0].name\","
        "\"Scheduler.running_commands[0].parent_id\","
        "\"Scheduler.running_commands[1].name\"\n"
        "1,\"Drive\",,\"Aim\"\n2,<invalid>,<invalid>,<invalid>\n"
        "3,,,\n4,\"\",7,\n");
  CHECK(Export({"Scheduler"}, true, true, 0,
               [](dlt::CsvFieldMap& fields) {
                 std::erase_if(fields.at("Scheduler"), [](const auto& path) {
                   return path != dlt::CsvFieldPath{"running_commands",
                                                    size_t{0}, "parent_id"};
                 });
               }) ==
        "Timestamp,\"Scheduler.running_commands[0].parent_id\"\n"
        "1,\n2,<invalid>\n3,\n4,7\n");
}

TEST_CASE_METHOD(CsvExportTest, "CSV decodes protobuf maps, bytes and enums",
                 "[datalogtool]") {
  // Test contains map<string, bytes> data = 1 and repeated Status status = 2.
  AddDescriptor("proto:test.proto",
                "Cgp0ZXN0LnByb3RvImsKBFRlc3QSHQoEZGF0YRgBIAMoCzIPLlRlc3QuRGF0"
                "YUVudHJ5EhcKBnN0YXR1cxgCIAMoDjIHLlN0YXR1cxorCglEYXRhRW50cnkS"
                "CwoDa2V5GAEgASgJEg0KBXZhbHVlGAIgASgMOgI4ASoZCgZTdGF0dXMSBwoD"
                "T2ZmEAASBgoCT24QAWIGcHJvdG8z");
  int entry = writer.Start("test", "proto:Test");
  const uint8_t data[] = {0x0a, 6,    0x0a, 1, 'k', 0x12, 1,
                          0x01, 0x12, 3,    0, 1,   42};
  writer.AppendRaw(entry, data, 1'000'000'000);
  auto csv = Export({"test"}, true);
  constexpr std::string_view PREFIX = "Timestamp,\"test\"\n1,";
  REQUIRE(csv.starts_with(PREFIX));
  CHECK(ReadJson(std::string_view{csv}.substr(PREFIX.size())) ==
        json::parse_or_throw(
            R"({"data":{"k":"AQ=="},"status":["Off","On",42]})"));
  CHECK(Export({"test"}, true, true) ==
        "Timestamp,\"test.data.k\",\"test.status[0]\",\"test.status[1]\","
        "\"test.status[2]\"\n1,\"AQ==\",\"Off\",\"On\",42\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "CSV discovers protobuf defaults and oneofs in map values",
                 "[datalogtool]") {
  // Test has map<sint32, Reading> sensors. Reading has an implicit uint32
  // count and a oneof with active, code and missing.
  AddDescriptor("proto:test.proto",
                "Cgp0ZXN0LnByb3RvInYKB1JlYWRpbmcSFAoFY291bnQYASABKA1SBWNvdW50"
                "EhgKBmFjdGl2ZRgCIAEoCEgAUgZhY3RpdmUSFAoEY29kZRgDIAEoDUgAUgRj"
                "b2RlEhoKB21pc3NpbmcYBCABKAlIAFIHbWlzc2luZ0IJCgdyZWFkaW5nInoK"
                "BFRlc3QSLAoHc2Vuc29ycxgBIAMoCzISLlRlc3QuU2Vuc29yc0VudHJ5Ugdz"
                "ZW5zb3JzGkQKDFNlbnNvcnNFbnRyeRIQCgNrZXkYASABKBFSA2tleRIeCgV2"
                "YWx1ZRgCIAEoCzIILlJlYWRpbmdSBXZhbHVlOgI4AWIGcHJvdG8z");
  int entry = writer.Start("test", "proto:Test");
  // The first reading explicitly sets active to false. The next switches
  // to code and adds an empty reading under a new key.
  const uint8_t first[] = {0x0a, 6, 8, 1, 0x12, 2, 0x10, 0};
  const uint8_t second[] = {0x0a, 6,    8, 1, 0x12, 2,    0x18,
                            42,   0x0a, 4, 8, 4,    0x12, 0};
  writer.AppendRaw(entry, first, 1'000'000'000);
  writer.AppendRaw(entry, second, 2'000'000'000);
  CHECK(Export({"test"}, true, true) ==
        "Timestamp,\"test.sensors.-1.active\",\"test.sensors.-1.code\","
        "\"test.sensors.-1.count\",\"test.sensors.2.count\"\n"
        "1,false,,0,\n2,,42,0,0\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "CSV preserves fields across empty protobuf map values",
                 "[datalogtool]") {
  // Event has map<uint32, Track> tracks. Track has optional value and next,
  // repeated uint32 ids and repeated Track sub.
  AddDescriptor("proto:sparse.proto",
                "CgxzcGFyc2UucHJvdG8iZQoFVHJhY2sSFAoFdmFsdWUYASABKA1SBXZhbHVl"
                "EhAKA2lkcxgCIAMoDVIDaWRzEhgKA3N1YhgDIAMoCzIGLlRyYWNrUgNzdWIS"
                "GgoEbmV4dBgEIAEoCzIGLlRyYWNrUgRuZXh0InYKBUV2ZW50EioKBnRyYWNr"
                "cxgBIAMoCzISLkV2ZW50LlRyYWNrc0VudHJ5UgZ0cmFja3MaQQoLVHJhY2tz"
                "RW50cnkSEAoDa2V5GAEgASgNUgNrZXkSHAoFdmFsdWUYAiABKAsyBi5UcmFj"
                "a1IFdmFsdWU6AjgB");
  int entry = writer.Start("event", "proto:Event");
  // Key 1 becomes empty, key 2 gains a nested field, and key 3 contains
  // only empty submessages.
  const uint8_t first[] = {0x0a, 6, 8,    1, 0x12, 2, 8,    7,
                           0x0a, 4, 8,    2, 0x12, 0, 0x0a, 8,
                           8,    3, 0x12, 4, 0x1a, 0, 0x22, 0};
  const uint8_t second[] = {0x0a, 4, 8,    1, 0x12, 0, 0x0a, 12, 8,    2,
                            0x12, 8, 0x1a, 0, 0x1a, 4, 0x22, 2,  0x10, 9};
  writer.AppendRaw(entry, first, 1'000'000'000);
  writer.AppendRaw(entry, second, 2'000'000'000);
  CHECK(Export({"event"}, true, true) ==
        "Timestamp,\"event.tracks.1.value\","
        "\"event.tracks.2.sub[1].next.ids[0]\"\n"
        "1,7,\n2,,9\n");
}

TEST_CASE_METHOD(
    CsvExportTest,
    "CSV preserves sparse repeated protobuf indices across samples",
    "[datalogtool]") {
  // Event has repeated Group groups and uint32 count. Each group has
  // repeated Reading cells with an optional uint32 value.
  AddDescriptor(
      "proto:groups.proto",
      "Cgxncm91cHMucHJvdG8iLgoHUmVhZGluZxIZCgV2YWx1ZRgBIAEoDUgAUgV2YWx1"
      "ZYgBAUIICgZfdmFsdWUiJwoFR3JvdXASHgoFY2VsbHMYASADKAsyCC5SZWFkaW5n"
      "UgVjZWxscyI9CgVFdmVudBIeCgZncm91cHMYASADKAsyBi5Hcm91cFIGZ3JvdXBz"
      "EhQKBWNvdW50GAIgASgNUgVjb3VudGIGcHJvdG8z");
  int entry = writer.Start("event", "proto:Event");
  // Only groups[1].cells[2] has a value, then only groups[0].cells[1].
  const uint8_t first[] = {10, 0, 10, 8, 10, 0, 10, 0, 10, 2, 8, 7};
  const uint8_t second[] = {10, 6, 10, 0, 10, 2, 8,  0,
                            10, 6, 10, 0, 10, 0, 10, 0};
  writer.AppendRaw(entry, first, 1'000'000'000);
  writer.AppendRaw(entry, second, 2'000'000'000);
  CHECK(Export({"event"}, true, true) ==
        "Timestamp,\"event.count\",\"event.groups[0].cells[1].value\","
        "\"event.groups[1].cells[2].value\"\n"
        "1,0,,7\n2,0,0,\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "CSV merges scalar and repeated paths across protobuf starts",
                 "[datalogtool]") {
  // Values has repeated uint32 value, Batches has repeated Values value,
  // and Single has uint32 value and Values nested.
  AddDescriptor("proto:shape.proto",
                "CgtzaGFwZS5wcm90byIXCgZWYWx1ZXMSDQoFdmFsdWUYASADKA0iIQoHQmF0"
                "Y2hlcxIWCgV2YWx1ZRgBIAMoCzIHLlZhbHVlcyIwCgZTaW5nbGUSDQoFdmFs"
                "dWUYASABKA0SFwoGbmVzdGVkGAIgASgLMgcuVmFsdWVzYgZwcm90bzM=");
  int entry = writer.Start("test", "proto:Values");
  const uint8_t values[] = {0x0a, 2, 3, 4};
  writer.AppendRaw(entry, values, 1'000'000'000);
  writer.AppendRaw(entry, std::span<const uint8_t>{}, 2'000'000'000);
  writer.Finish(entry);
  entry = writer.Start("test", "proto:Batches");
  const uint8_t batch[] = {0x0a, 3, 0x0a, 1, 5};
  writer.AppendRaw(entry, batch, 3'000'000'000);
  writer.Finish(entry);
  entry = writer.Start("test", "proto:Single");
  const uint8_t single[] = {8, 6, 0x12, 3, 0x0a, 1, 7};
  writer.AppendRaw(entry, single, 4'000'000'000);

  CHECK(Export({"test"}, true, true) ==
        "Timestamp,\"test.nested.value[0]\",\"test.value\",\"test.value[0]\","
        "\"test.value[0].value[0]\",\"test.value[1]\"\n"
        "1,,,3,,4\n2,,,,,\n3,,,,5,\n4,7,6,,,\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "CSV preserves selected schema records and empty structs",
                 "[datalogtool]") {
  writer.AddSchema("struct:Empty", "structschema", "", 1);
  AddDescriptor("proto:x", "CgF4");  // FileDescriptorProto with name "x".
  int entry = writer.Start("empty", "struct:Empty");
  writer.AppendRaw(entry, std::span<const uint8_t>{}, 1'000'000'000);
  CHECK(Export({"/.schema/struct:Empty", "/.schema/proto:x", "empty"}) ==
        "Timestamp,Name,Value\n"
        "0,\"/.schema/struct:Empty\",\"\"\n"
        "0,\"/.schema/proto:x\",\"CgF4\"\n"
        "1,\"empty\",\"{}\"\n");
}

TEST_CASE_METHOD(CsvExportTest,
                 "CSV rejects malformed or unresolved structures",
                 "[datalogtool]") {
  writer.AddSchema("struct:Point", "structschema", "double x");
  writer.AddSchema("struct:Unresolved", "structschema", "Missing m");
  writer.AddSchema("struct:Empty", "structschema", "");
  const uint8_t data[] = {1};
  for (auto type : {"struct:Point", "struct:Point[]", "struct:Unresolved",
                    "struct:Missing", "proto:Missing", "struct:Empty[]"}) {
    int entry = writer.Start("entry", type);
    writer.AppendRaw(entry, data, 1'000'000'000);
    writer.Finish(entry);
  }
  int entry = writer.Start("entry", "struct:Point");
  writer.AppendDouble(entry, 1.25, 2'000'000'000);
  CHECK(Export({"entry"}) ==
        "Timestamp,Name,Value\n"
        "1,\"entry\",<invalid>\n1,\"entry\",<invalid>\n1,\"entry\",<invalid>\n"
        "1,\"entry\",<invalid>\n1,\"entry\",<invalid>\n1,\"entry\",<invalid>\n"
        "2,\"entry\",\"{\"\"x\"\":1.25}\"\n");
}
