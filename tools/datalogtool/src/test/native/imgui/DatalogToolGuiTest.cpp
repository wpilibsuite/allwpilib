// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <stdint.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <imgui_test_engine/imgui_te_context.h>

#include "wpi/datalog/DataLogWriter.hpp"
#include "wpi/glass/Context.hpp"
#include "wpi/glass/Storage.hpp"
#include "wpi/gui/test/GuiTestEngineRunner.hpp"
#include "wpi/util/Base64.hpp"

void Application(std::string_view saveDir,
                 std::span<const std::string_view> filenames);
void AddInputFile(std::string_view filename);

namespace {
bool WaitForRow(ImGuiTestContext* ctx, const std::filesystem::path& path,
                std::string_view expected) {
  for (int i = 0; i < 100; ++i) {
    std::ifstream input{path};
    std::string line;
    while (std::getline(input, line)) {
      if (line == expected) {
        return true;
      }
    }
    ctx->Yield();
  }
  return false;
}

void RegisterDatalogToolGuiTests(ImGuiTestEngine* engine) {
  ImGuiTest* test = IM_REGISTER_TEST(engine, "datalogtool", "default_windows");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    ctx->Yield(3);
    IM_CHECK(ctx->WindowInfo("Input Files").ID != 0);
    IM_CHECK(ctx->WindowInfo("Entries").ID != 0);
    IM_CHECK(ctx->WindowInfo("Output").ID != 0);
  };

  test = IM_REGISTER_TEST(engine, "datalogtool", "startup_files");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    ctx->Yield(3);
    ctx->SetRef("Input Files/Input Files");
    IM_CHECK(ctx->ItemExists("startup first/X"));
    IM_CHECK(ctx->ItemExists("startup second/X"));
    IM_CHECK(ctx->ItemExists("startup missing/X"));

    // Both files use the same entry and type names but different schemas.
    auto dir = std::filesystem::path{wpi::glass::GetStorageDir()};
    auto& storage = wpi::glass::GetStorageRoot().GetChild("output");
    storage.GetString("outputFolder") = dir.string();
    ctx->SetRef("Output");
    ctx->Yield();
    ctx->ItemClick("Export CSV");
    auto waitForRow = [&](const char* file, std::string_view expected) {
      return WaitForRow(ctx, dir / file, expected);
    };
    IM_CHECK(waitForRow("startup first.csv", R"(1,"sample","{""x"":-1}")"));
    IM_CHECK(waitForRow("startup second.csv", R"(1,"sample","{""y"":255}")"));

    constexpr const char* EXPAND = "Expand struct and protobuf fields";
    IM_CHECK(!ctx->ItemExists(EXPAND));
    ctx->ComboClick("Style/Table");
    IM_CHECK(!storage.GetBool("expandFields"));
    ctx->ItemCheck(EXPAND);
    IM_CHECK(storage.GetBool("expandFields"));
    ctx->ComboClick("Style/List");
    ctx->Yield(2);
    IM_CHECK(!ctx->ItemExists(EXPAND));
    ctx->ComboClick("Style/Table");
    ctx->Yield();
    IM_CHECK(ctx->ItemIsChecked(EXPAND));

    dir /= "expanded";
    std::filesystem::create_directory(dir);
    storage.GetString("outputFolder") = dir.string();
    ctx->Yield();
    ctx->ItemClick("Export CSV");
    IM_CHECK(waitForRow(
        "startup first.csv",
        R"(Timestamp,"/.schema/struct:Coords","/.schema/struct:Sample",)"
        R"("coords.pos.x","coords.posx","sample.x")"));
    IM_CHECK(waitForRow("startup first.csv", "1,,,17,23,-1"));
    IM_CHECK(waitForRow(
        "startup second.csv",
        R"(Timestamp,"/.schema/proto:test.proto","/.schema/struct:Sample",)"
        R"("robot/events.motors.left###motor",)"
        R"("robot/events.motors[""motor\u0000left""]",)"
        R"("robot/events.motors[""motor\u0000right""]",)"
        R"("robot/events.motors.right###motor",)"
        R"("robot/events.values[0]","robot/events.values[1]","sample.y")"));
    IM_CHECK(waitForRow("startup second.csv", "1,,,5,7,8,6,3,4,255"));
    // A whole entry keeps its single column when the type changes.
    IM_CHECK(waitForRow(
        "mixed.csv", R"(Timestamp,"/.schema/struct:Point","coords","point")"));
    IM_CHECK(waitForRow("mixed.csv", R"(2,,"plain","other data")"));

    ctx->SetRef("Entries/Entries");
    // $$0 matches the integer ID separating each level of the tree.
    // The nested pos.x and its sibling posx must have distinct widget IDs.
    ctx->ItemOpen("coords");
    ctx->ItemOpen("coords/$$0/pos");
    ctx->ItemUncheck("coords/$$0/posx");
    IM_CHECK(ctx->ItemIsChecked("coords/$$0/pos/$$0/x"));
    ctx->ItemClose("coords");
    ctx->ItemOpen("sample");
    ctx->ItemUncheck("sample/$$0/x");
    IM_CHECK(ctx->ItemIsChecked("sample/$$0/y"));
    ctx->ItemOpen("robot");
    ctx->ItemOpen("robot/$$0/events");
    ctx->SetRef("Entries/Entries/robot/$$0/events/$$0");
    // Both pairs of keys must be selectable, including text after a null.
    ctx->ItemOpen("motors");
    ImGuiTestItemList motors;
    ctx->GatherItems(&motors, "motors/$$0", 1);
    IM_CHECK_EQ(motors.GetSize(), 4);
    ctx->ItemUncheck(motors[3]->ID);
    ctx->ItemUncheck(motors[2]->ID);
    IM_CHECK(ctx->ItemIsChecked(motors[0]->ID));
    IM_CHECK(ctx->ItemIsChecked(motors[1]->ID));
    ctx->ItemClose("motors");
    ctx->ItemOpen("values");
    ctx->ItemUncheck("##check_values");
    auto value0 = ctx->GetID("values/$$0/[0]");
    auto value1 = ctx->GetID("values/$$0/[1]");
    IM_CHECK(!ctx->ItemIsChecked(value0));
    IM_CHECK(!ctx->ItemIsChecked(value1));
    ctx->ItemCheck(value1);

    // Leaving expanded mode hides the fields but preserves the selection.
    ctx->SetRef("Output");
    ctx->ItemUncheck(EXPAND);
    ctx->Yield(2);
    ctx->SetRef("Entries/Entries");
    IM_CHECK(!ctx->ItemExists("sample/$$0/x"));
    IM_CHECK(ctx->ItemIsChecked("sample"));
    ctx->SetRef("Output");
    ctx->ItemCheck(EXPAND);
    dir /= "filtered";
    std::filesystem::create_directory(dir);
    storage.GetString("outputFolder") = dir.string();
    ctx->Yield(2);
    ctx->ItemClick("Export CSV");
    IM_CHECK(waitForRow(
        "startup first.csv",
        R"(Timestamp,"/.schema/struct:Coords","/.schema/struct:Sample","coords.pos.x")"));
    IM_CHECK(waitForRow("startup first.csv", "1,,,17"));
    IM_CHECK(waitForRow(
        "startup second.csv",
        R"(Timestamp,"/.schema/proto:test.proto","/.schema/struct:Sample",)"
        R"("robot/events.motors.left###motor",)"
        R"("robot/events.motors[""motor\u0000left""]",)"
        R"("robot/events.values[1]","sample.y")"));
    IM_CHECK(waitForRow("startup second.csv", "1,,,5,7,4,255"));
    ctx->SetRef("Entries/Entries");
    // Selecting the containing folder also checks all nested fields.
    ctx->ItemCheck("##check_robot");
    IM_CHECK(ctx->ItemIsChecked(value0));
    IM_CHECK(ctx->ItemIsChecked(value1));
    ctx->ItemUncheck("##check_robot");
    IM_CHECK(!ctx->ItemIsChecked(value0));
    IM_CHECK(!ctx->ItemIsChecked(value1));
    ctx->ItemCheck("##check_sample");
    IM_CHECK(ctx->ItemIsChecked("sample/$$0/x"));
    IM_CHECK(ctx->ItemIsChecked("sample/$$0/y"));
    ctx->SetRef("Output");
    ctx->ItemUncheck(EXPAND);

    // The tree merges "point" and "point/" into one node. Flat view must
    // still let us reselect a field of the entry hidden by that merge.
    auto toggleTree = [&] {
      ctx->MouseMoveToPos(ctx->GetWindowTitlebarPoint("//Entries"));
      ctx->MouseClick(ImGuiMouseButton_Right);
      ctx->ItemClick("//$FOCUSED/Tree View");
      ctx->Yield();
    };
    toggleTree();
    ctx->SetRef("Entries/Entries");
    ctx->ItemUncheck("point");
    ctx->SetRef("Output");
    ctx->ItemCheck(EXPAND);
    ctx->SetRef("Entries/Entries");
    ctx->ItemOpen("point");
    ctx->ItemCheck("point/$$0/x");
    ctx->SetRef("Output");
    dir /= "flat";
    std::filesystem::create_directory(dir);
    storage.GetString("outputFolder") = dir.string();
    ctx->ItemClick("Export CSV");
    IM_CHECK(waitForRow(
        "flat.csv",
        R"(Timestamp,"/.schema/struct:Point","point.x","point/.x","point/.y")"));
    IM_CHECK(waitForRow("flat.csv", "1,,1,3,4"));
    IM_CHECK(waitForRow("mixed.csv",
                        R"(Timestamp,"/.schema/struct:Point","point.x")"));
    IM_CHECK(waitForRow("mixed.csv", "1,,1"));
    toggleTree();

    // Closing the only input with a selected sample field must also
    // deselect the whole entry while the Entries window is collapsed.
    ctx->SetRef("Entries/Entries");
    ctx->ItemOpen("sample");
    ctx->ItemUncheck("sample/$$0/y");
    ctx->WindowCollapse("//Entries", true);
    ctx->SetRef("Output");
    ctx->ItemUncheck(EXPAND);
    ctx->ComboClick("Style/List");

    // The repeated startup filename should only create one row.
    ctx->SetRef("Input Files/Input Files");
    ctx->ItemClick("startup first/X");
    ctx->Yield(3);
    IM_CHECK(!ctx->ItemExists("startup first/X"));
    IM_CHECK(ctx->ItemExists("startup second/X"));
    ctx->SetRef("Output");
    ctx->ComboClick("Style/Table");
    dir /= "collapsed";
    std::filesystem::create_directory(dir);
    storage.GetString("outputFolder") = dir.string();
    ctx->ItemClick("Export CSV");
    IM_CHECK(waitForRow(
        "startup second.csv",
        R"(Timestamp,"/.schema/proto:test.proto","/.schema/struct:Sample")"));
    // Closing the only log with coords.pos.x must not select the plain
    // coords entry in the remaining log.
    IM_CHECK(waitForRow("mixed.csv",
                        R"(Timestamp,"/.schema/struct:Point","point")"));
    ctx->WindowCollapse("//Entries", false);
    ctx->ItemCheck(EXPAND);
    ctx->Yield(2);
    ctx->SetRef("Entries/Entries");
    IM_CHECK(!ctx->ItemIsChecked("coords"));
    IM_CHECK(!ctx->ItemExists("sample/$$0/x"));
    IM_CHECK(ctx->ItemExists("sample/$$0/y"));
    IM_CHECK(!ctx->ItemIsChecked("sample/$$0/y"));
    ctx->SetRef("Output");
    ctx->ItemUncheck(EXPAND);
    ctx->ComboClick("Style/List");
  };

  test = IM_REGISTER_TEST(engine, "datalogtool", "close_inputs");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    auto dir = std::filesystem::path{wpi::glass::GetStorageDir()} / "closed";
    std::filesystem::create_directory(dir);
    auto& storage = wpi::glass::GetStorageRoot().GetChild("output");
    storage.GetString("outputFolder") = dir.string();
    ctx->SetRef("Output");
    ctx->ComboClick("Style/Table");
    ctx->ItemCheck("Expand struct and protobuf fields");
    ctx->Yield(3);
    ctx->SetRef("Entries/Entries");
    ctx->ItemOpen("left");
    ctx->ItemUncheck("left/$$0/y");
    ctx->ItemOpen("right");
    ctx->ItemUncheck("right/$$0/x");

    // Selecting the only field must still exclude plain samples.
    ctx->ItemUncheck("##check_single");
    ctx->ItemOpen("single");
    ctx->ItemCheck("single/$$0/x");
    ctx->ItemUncheck("##check_whole");
    ctx->ItemCheck("##check_whole");

    // Left loses its unchecked field first, right its checked field.
    // Left must keep its field column even though the log also has strings.
    ctx->WindowCollapse("//Entries", true);
    ctx->SetRef("Input Files/Input Files");
    ctx->ItemClick("fields y/X");
    ctx->SetRef("Output");
    ctx->ItemClick("Export CSV");
    IM_CHECK(WaitForRow(
        ctx, dir / "fields x.csv",
        R"(Timestamp,"/.schema/struct:Axis","left.x","single.x","whole.x")"));
    IM_CHECK(WaitForRow(ctx, dir / "fields x.csv", "1,,17,17,17"));
    IM_CHECK(WaitForRow(ctx, dir / "strings.csv", R"(Timestamp,"whole")"));

    // Only the whole-entry selection survives both closures.
    ctx->SetRef("Input Files/Input Files");
    ctx->ItemClick("fields x/X");
    ctx->WindowCollapse("//Entries", false);
    ctx->SetRef("Entries/Entries");
    IM_CHECK(!ctx->ItemIsChecked("left"));
    IM_CHECK(!ctx->ItemIsChecked("right"));
    IM_CHECK(!ctx->ItemIsChecked("single"));
    IM_CHECK(ctx->ItemIsChecked("whole"));
    ctx->SetRef("Output");
    ctx->ItemUncheck("Expand struct and protobuf fields");
    ctx->ComboClick("Style/List");
  };

  test = IM_REGISTER_TEST(engine, "datalogtool", "pending_fields");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    auto dir = std::filesystem::path{wpi::glass::GetStorageDir()} / "pending";
    std::filesystem::create_directory(dir);
    auto& storage = wpi::glass::GetStorageRoot().GetChild("output");
    storage.GetString("outputFolder") = dir.string();
    auto first = (dir / "previous.wpilog").string();
    auto second = (dir / "next.wpilog").string();
    for (const auto& filename : {first, second}) {
      std::error_code ec;
      wpi::log::DataLogWriter writer{filename, ec};
      IM_CHECK(!ec);
      writer.AddSchema("struct:Pair", "structschema", "uint8 x; uint8 y");
      const uint8_t data[] = {7, 8};
      writer.AppendRaw(writer.Start("pair", "struct:Pair"), data,
                       1'000'000'000);
      if (filename == first) {
        writer.AppendRaw(writer.Start("changed", "struct:Pair"), data,
                         1'000'000'000);
      } else {
        writer.AppendString(writer.Start("changed", "string"), "plain",
                            1'000'000'000);
      }
      writer.Flush();
    }

    AddInputFile(first);
    ctx->SetRef("Output");
    ctx->ComboClick("Style/Table");
    ctx->ItemCheck("Expand struct and protobuf fields");
    ctx->Yield(3);
    ctx->SetRef("Entries/Entries");
    ctx->ItemOpen("pair");
    ctx->ItemUncheck("pair/$$0/y");
    ctx->ItemOpen("changed");
    ctx->ItemUncheck("changed/$$0/y");

    // Closing the original log must resolve the selection even before we
    // switch back to expanded mode. Only pair still has the selected x.
    ctx->SetRef("Output");
    ctx->ItemUncheck("Expand struct and protobuf fields");
    ctx->ComboClick("Style/List");
    AddInputFile(second);
    ctx->Yield(3);
    ctx->SetRef("Input Files/Input Files");
    ctx->ItemClick("previous/X");
    ctx->SetRef("Entries/Entries");
    for (int i = 0; i < 100 && ctx->ItemIsChecked("changed"); ++i) {
      ctx->Yield();
    }
    IM_CHECK(!ctx->ItemIsChecked("changed"));
    IM_CHECK(ctx->ItemIsChecked("pair"));

    ctx->SetRef("Output");
    auto list = dir / "list";
    std::filesystem::create_directory(list);
    storage.GetString("outputFolder") = list.string();
    ctx->ItemClick("Export CSV");
    IM_CHECK(WaitForRow(ctx, list / "next.csv", "Timestamp,Name,Value"));
    std::ifstream input{list / "next.csv"};
    bool sawPair = false;
    for (std::string line; std::getline(input, line);) {
      IM_CHECK(!line.starts_with(R"(1,"changed",)"));
      sawPair |= line.starts_with(R"(1,"pair",)");
    }
    IM_CHECK(sawPair);

    auto table = dir / "table";
    std::filesystem::create_directory(table);
    storage.GetString("outputFolder") = table.string();
    ctx->ComboClick("Style/Table");
    ctx->ItemClick("Export CSV");
    IM_CHECK(WaitForRow(ctx, table / "next.csv",
                        R"(Timestamp,"/.schema/struct:Pair","pair")"));

    storage.GetString("outputFolder") = dir.string();
    ctx->ItemCheck("Expand struct and protobuf fields");
    ctx->Yield(3);
    ctx->ItemClick("Export CSV");
    IM_CHECK(WaitForRow(ctx, dir / "next.csv",
                        R"(Timestamp,"/.schema/struct:Pair","pair.x")"));
    IM_CHECK(WaitForRow(ctx, dir / "next.csv", "1,,7"));
    ctx->SetRef("Entries/Entries");
    IM_CHECK(ctx->ItemIsChecked("pair/$$0/x"));
    IM_CHECK(!ctx->ItemIsChecked("pair/$$0/y"));
    IM_CHECK(!ctx->ItemIsChecked("changed"));
    ctx->SetRef("Output");
    ctx->ItemUncheck("Expand struct and protobuf fields");
    ctx->ComboClick("Style/List");
  };

  test = IM_REGISTER_TEST(engine, "datalogtool", "timestamp_fuzziness");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    ctx->SetRef("Output");
    auto& storage = wpi::glass::GetStorageRoot().GetChild("output");
    ctx->ComboClick("Style/List");
    IM_CHECK(!ctx->ItemExists("Timestamp fuzziness (ms)"));
    ctx->ComboClick("Style/Table");
    IM_CHECK(ctx->ItemExists("Timestamp fuzziness (ms)"));
    ctx->ItemInputValue("Timestamp fuzziness (ms)", "0.125");
    IM_CHECK_EQ(storage.GetDouble("timestampFuzzinessMs"), 0.125);
    ctx->ComboClick("Style/List");
    ctx->ComboClick("Style/Table");
    IM_CHECK_EQ(storage.GetDouble("timestampFuzzinessMs"), 0.125);
    ctx->ItemInputValue("Timestamp fuzziness (ms)", "-1");
    IM_CHECK_EQ(storage.GetDouble("timestampFuzzinessMs"), 0.0);
    ctx->ComboClick("Style/List");
  };
}

void RunApplicationWithFiles(std::string_view saveDir) {
  auto first =
      (std::filesystem::path{saveDir} / "startup first.wpilog").string();
  auto second =
      (std::filesystem::path{saveDir} / "startup second.wpilog").string();
  auto missing =
      (std::filesystem::path{saveDir} / "startup missing.wpilog").string();
  for (const auto& filename : {first, second}) {
    std::error_code ec;
    wpi::log::DataLogWriter writer{filename, ec};
    if (ec) {
      throw std::system_error{ec};
    }
    writer.AddSchema("struct:Sample", "structschema",
                     filename == first ? "int8 x" : "uint8 y");
    if (filename == first) {
      writer.AddSchema("struct:Coords", "structschema",
                       "Sample pos; uint8 posx");
      const uint8_t coords[] = {17, 23};
      writer.AppendRaw(writer.Start("coords", "struct:Coords"), coords,
                       1'000'000'000);
    } else {
      // message Test {
      //   repeated uint32 values = 1;
      //   map<string, uint32> motors = 2;
      // }
      std::vector<uint8_t> descriptor;
      wpi::util::Base64Decode(
          "Cgp0ZXN0LnByb3RvIoQBCgRUZXN0EhYKBnZhbHVlcxgBIAMoDVIGdmFsdWVzEikK"
          "Bm1vdG9ycxgCIAMoCzIRLlRlc3QuTW90b3JzRW50cnlSBm1vdG9ycxo5CgtNb3Rv"
          "cnNFbnRyeRIQCgNrZXkYASABKAlSA2tleRIUCgV2YWx1ZRgCIAEoDVIFdmFsdWU6"
          "AjgBYgZwcm90bzM=",
          &descriptor);
      writer.AddSchema("proto:test.proto", "proto:FileDescriptorProto",
                       descriptor);
      int events = writer.Start("robot/events", "proto:Test");
      // values = [3, 4], motors = {"left###motor": 5, "right###motor": 6,
      //                            "motor\0left": 7, "motor\0right": 8}
      std::vector<uint8_t> values;
      wpi::util::Base64Decode(
          "CgIDBBIQCgxsZWZ0IyMjbW90b3IQBRIRCg1yaWdodCMjI21vdG9yEAYSDgoKbW90"
          "b3IAbGVmdBAHEg8KC21vdG9yAHJpZ2h0EAg=",
          &values);
      writer.AppendRaw(events, values, 1'000'000'000);
    }
    int entry = writer.Start("sample", "struct:Sample");
    const uint8_t sample[] = {0xff};
    writer.AppendRaw(entry, sample, 1'000'000'000);
    writer.Flush();
  }

  auto flat = (std::filesystem::path{saveDir} / "flat.wpilog").string();
  auto mixed = (std::filesystem::path{saveDir} / "mixed.wpilog").string();
  for (const auto& filename : {flat, mixed}) {
    std::error_code ec;
    wpi::log::DataLogWriter writer{filename, ec};
    if (ec) {
      throw std::system_error{ec};
    }
    writer.AddSchema("struct:Point", "structschema", "uint8 x; uint8 y");
    const uint8_t a[] = {1, 2};
    int point = writer.Start("point", "struct:Point");
    writer.AppendRaw(point, a, 1'000'000'000);
    if (filename == mixed) {
      writer.Finish(point);
      writer.AppendString(writer.Start("point", "string"), "other data",
                          2'000'000'000);
      writer.AppendString(writer.Start("coords", "string"), "plain",
                          2'000'000'000);
    } else {
      const uint8_t b[] = {3, 4};
      writer.AppendRaw(writer.Start("point/", "struct:Point"), b,
                       1'000'000'000);
    }
    writer.Flush();
  }
  auto x = (std::filesystem::path{saveDir} / "fields x.wpilog").string();
  auto y = (std::filesystem::path{saveDir} / "fields y.wpilog").string();
  auto strings = (std::filesystem::path{saveDir} / "strings.wpilog").string();
  for (const auto& filename : {x, y, strings}) {
    std::error_code ec;
    wpi::log::DataLogWriter writer{filename, ec};
    if (ec) {
      throw std::system_error{ec};
    }
    if (filename != strings) {
      writer.AddSchema("struct:Axis", "structschema",
                       filename == x ? "uint8 x" : "uint8 y");
    }
    for (std::string_view name : {"left", "right", "single", "whole"}) {
      if (name == "single" && filename == y) {
        continue;
      }
      if (filename != strings) {
        int entry = writer.Start(name, "struct:Axis");
        const uint8_t data[] = {17};
        writer.AppendRaw(entry, data, 1'000'000'000);
        writer.Finish(entry);
      }
      if (filename == strings ||
          (filename == x && (name == "left" || name == "single"))) {
        writer.AppendString(writer.Start(name, "string"), "plain",
                            2'000'000'000);
      }
    }
    writer.Flush();
  }
  std::array<std::string_view, 9> filenames{
      first, second, missing, first, flat, mixed, x, y, strings};
  Application(saveDir, filenames);
}
}  // namespace

int main(int argc, char** argv) {
  return wpi::gui::test::RunTestApp("datalogtool", RunApplicationWithFiles,
                                    RegisterDatalogToolGuiTests, argc, argv);
}
