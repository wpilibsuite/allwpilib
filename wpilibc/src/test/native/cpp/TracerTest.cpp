// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/system/Tracer.hpp"

#include <stdint.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <queue>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/simulation/SimHooks.hpp"
#include "wpi/util/SmallString.hpp"
#include "wpi/util/raw_ostream.hpp"
#include "wpi/util/string.hpp"

using namespace wpi;

namespace {
constexpr int MAX_PENDING_REPORTS = 16;
std::mutex reportsMutex;

struct Report {
  std::string message;
  std::thread::id thread;
  bool hasStack;
};

struct Reports {
  std::queue<Report> messages;
  std::counting_semaphore<> available{0};
  std::binary_semaphore release{0};
  std::atomic_bool timedOut{false};

  Report Next() {
    REQUIRE(available.try_acquire_for(std::chrono::seconds{5}));
    std::scoped_lock lock{reportsMutex};
    auto report = std::move(messages.front());
    messages.pop();
    return report;
  }
};

// The HAL hook can still be running when an assertion fails.
std::shared_ptr<Reports> currentReports;

class TracerTest {
 public:
  TracerTest() {
    sim::PauseTiming();
    sim::StepTiming(1.1_s);
    {
      std::scoped_lock lock{reportsMutex};
      currentReports = reports;
    }
    HALSIM_SetSendError([](HAL_Bool, int32_t, const WPI_String* details,
                           const WPI_String*, const WPI_String* stack,
                           HAL_Bool) {
      auto message = wpi::util::to_string_view(details);
      if (!message.starts_with("Warning: \tTracerTest")) {
        return 0;
      }
      std::shared_ptr<Reports> target;
      {
        std::scoped_lock lock{reportsMutex};
        target = currentReports;
        if (!target) {
          return 0;
        }
        target->messages.push({std::string{message}, std::this_thread::get_id(),
                               stack->len != 0});
      }
      target->available.release();
      if (message.contains("TracerTestBlock")) {
        target->timedOut =
            !target->release.try_acquire_for(std::chrono::seconds{5});
      } else if (message.contains("TracerTestFail")) {
        throw std::runtime_error{"test reporting failure"};
      }
      return 0;
    });
  }

  ~TracerTest() {
    HALSIM_SetSendError(nullptr);
    {
      std::scoped_lock lock{reportsMutex};
      currentReports.reset();
    }
    sim::ResumeTiming();
  }

  void BlockReporter() {
    Tracer tracer;
    tracer.AddEpoch("TracerTestBlock");
    tracer.PrintEpochs();
    auto first = reports->Next();
    REQUIRE(first.thread != std::this_thread::get_id());
    CHECK_FALSE(first.hasStack);
  }

  std::shared_ptr<Reports> reports = std::make_shared<Reports>();
};
}  // namespace

TEST_CASE_METHOD(TracerTest, "TracerTest SharedRateLimit", "[wpilibc]") {
  Tracer tracer;
  wpi::util::SmallString<128> buf;
  wpi::util::raw_svector_ostream os{buf};
  sim::StepTiming(0.25_s);
  tracer.AddEpoch("TracerTestSync");
  tracer.PrintEpochs(os);
  CHECK(os.str() == "\tTracerTestSync: 0.250000s\n");

  sim::StepTiming(1_s);
  tracer.PrintEpochs();
  tracer.ClearEpochs();
  sim::StepTiming(0.125_s);
  tracer.AddEpoch("TracerTestNext");
  tracer.PrintEpochs();
  tracer.PrintEpochs(os);
  CHECK(os.str() == "\tTracerTestSync: 0.250000s\n");
  auto report = reports->Next();
  CHECK(report.message == "Warning: \tTracerTestNext: 0.125000s\n");
}

TEST_CASE_METHOD(TracerTest, "TracerTest SnapshotSurvivesReuse", "[wpilibc]") {
  BlockReporter();
  {
    Tracer tracer;
    sim::StepTiming(0.125_s);
    tracer.AddEpoch("TracerTestWork");
    tracer.PrintEpochs();
    tracer.ClearEpochs();
    sim::StepTiming(1.25_s);
    tracer.AddEpoch("TracerTestWork");
    tracer.PrintEpochs();
  }
  reports->release.release();
  auto first = reports->Next();
  auto second = reports->Next();
  CHECK(first.message == "Warning: \tTracerTestWork: 0.125000s\n");
  CHECK(second.message == "Warning: \tTracerTestWork: 1.250000s\n");
  CHECK_FALSE(reports->timedOut.load());
}

TEST_CASE_METHOD(TracerTest, "TracerTest FullQueueDropsNewReport",
                 "[wpilibc]") {
  BlockReporter();
  for (int i = 0; i < MAX_PENDING_REPORTS; ++i) {
    Tracer tracer;
    tracer.AddEpoch("TracerTestPending");
    tracer.PrintEpochs();
  }
  Tracer overflow;
  overflow.AddEpoch("TracerTestOverflow");
  overflow.PrintEpochs();
  reports->release.release();
  for (int i = 0; i < MAX_PENDING_REPORTS; ++i) {
    auto report = reports->Next();
    CHECK(report.message.contains("TracerTestPending"));
  }
  CHECK_FALSE(reports->timedOut.load());

  // Any queued overflow would arrive before this report.
  Tracer last;
  last.AddEpoch("TracerTestLast");
  last.PrintEpochs();
  auto report = reports->Next();
  CHECK(report.message.contains("TracerTestLast"));
}

TEST_CASE_METHOD(TracerTest, "TracerTest ReportingFailure", "[wpilibc]") {
  Tracer first;
  first.AddEpoch("TracerTestFail");
  first.PrintEpochs();
  Tracer second;
  second.AddEpoch("TracerTestNext");
  second.PrintEpochs();
  auto failed = reports->Next();
  auto next = reports->Next();
  CHECK(failed.message.contains("TracerTestFail"));
  CHECK(next.message.contains("TracerTestNext"));
  CHECK(failed.thread == next.thread);
}
