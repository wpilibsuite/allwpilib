// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string_view>

#include <imgui_test_engine/imgui_te_context.h>

#include "wpi/gui/test/GuiTestEngineRunner.hpp"
#include "wpi/nt/IntegerTopic.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"
#include "wpi/util/json.hpp"

void Application(std::string_view saveDir);

namespace {
void RegisterOutlineViewerGuiTests(ImGuiTestEngine* engine) {
  ImGuiTest* test = IM_REGISTER_TEST(engine, "outlineviewer", "entries_window");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    ctx->Yield(3);
    IM_CHECK(ctx->WindowInfo("Entries").ID != 0);
  };

  test = IM_REGISTER_TEST(engine, "outlineviewer", "property_named_open");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    auto topic = wpi::nt::NetworkTableInstance::GetDefault().GetIntegerTopic(
        "/PropertyTree");
    auto publisher = topic.Publish();
    topic.SetProperty("label", "example");
    ctx->SetRef("Entries");
    ctx->MenuClick("View/Show Properties");
    constexpr const char* PROPERTIES_TREE = R"(**/\/PropertyTree/{...})";
    ctx->ItemClick(PROPERTIES_TREE);
    ctx->Yield();
    IM_CHECK(ctx->ItemIsOpened(PROPERTIES_TREE));

    topic.SetProperty("open", true);
    ctx->Yield(3);
    IM_CHECK(ctx->ItemIsOpened(PROPERTIES_TREE));
    ctx->MenuClick("View/Show Properties");
  };

  test = IM_REGISTER_TEST(engine, "outlineviewer", "numeric_publish_dialog");
  test->TestFunc = [](ImGuiTestContext* ctx) {
    auto topic = wpi::nt::NetworkTableInstance::GetDefault().GetIntegerTopic(
        "/NumericPublish");
    auto publisher = topic.Publish();
    auto subscriber = topic.Subscribe(-1);
    ctx->Yield(3);

    auto editValue = [&] {
      ctx->SetRef("Entries");
      ctx->ItemClick(R"(**/\/NumericPublish/Publish...)");
      ctx->SetRef("//$FOCUSED");
      ctx->ItemClick("int");
      ctx->SetRef("Publish Value");
      ctx->ItemClick("Value");
      ctx->KeyCharsReplace("6*7");
    };

    editValue();
    ctx->ItemClick("Cancel");
    ctx->Yield();
    IM_CHECK_EQ(subscriber.GetAtomic().time, 0);

    editValue();
    ctx->KeyPress(ImGuiKey_Enter);
    ctx->Yield();
    IM_CHECK_EQ(subscriber.Get(), 42);
  };
}
}  // namespace

int main(int argc, char** argv) {
  return wpi::gui::test::RunTestApp("outlineviewer", Application,
                                    RegisterOutlineViewerGuiTests, argc, argv);
}
