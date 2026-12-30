// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/system/Tracer.hpp"

#include <chrono>
#include <cstddef>
#include <format>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <utility>

#include "wpi/hal/DriverStation.hpp"
#include "wpi/hal/cpp/MrcLibDs.hpp"
#include "wpi/system/Errors.hpp"
#include "wpi/util/SafeThread.hpp"
#include "wpi/util/SmallString.hpp"
#include "wpi/util/raw_ostream.hpp"

using namespace wpi;

namespace {
using Epochs = wpi::util::StringMap<std::chrono::nanoseconds>;
constexpr size_t MAX_PENDING_REPORTS = 16;

void FormatEpochs(wpi::util::raw_ostream& os, const Epochs& epochs) {
  for (const auto& [name, duration] : epochs) {
    os << std::format("\t{}: {:.6f}s\n", name, duration.count() / 1.0e9);
  }
}

class EpochReporter : public wpi::util::SafeThread {
 public:
  std::queue<Epochs> pending;

  void Main() override {
    for (;;) {
      Epochs epochs;
      {
        std::unique_lock lock{m_mutex};
        m_cond.wait(lock, [&] { return !m_active || !pending.empty(); });
        if (!m_active) {
          return;
        }
        epochs = std::move(pending.front());
        pending.pop();
      }

      try {
        wpi::util::SmallString<128> buf;
        wpi::util::raw_svector_ostream os{buf};
        os << "Warning: ";
        FormatEpochs(os, epochs);
        // The reporting thread's stack trace doesn't describe the overrun.
        wpi::hal::SendError(false, warn::Warning, os.str(), "PrintEpochs", "",
                            true);
      } catch (...) {
        // A failed report must not stop the shared worker.
      }
    }
  }
};

class EpochReporterOwner : public wpi::util::SafeThreadOwner<EpochReporter> {
 public:
  void Start() {
    std::call_once(m_start, [this] {
      wpi::util::SafeThreadOwner<EpochReporter>::Start();
      m_threadId = GetThreadSharedPtr()->m_threadId;
    });
  }

  void Shutdown() {
    // Also prevents a tracer constructed after HAL shutdown from starting work.
    std::call_once(m_start, [] {});
    if (m_threadId == std::this_thread::get_id()) {
      // An output hook can request shutdown from the reporter itself.
      if (auto thread = GetThreadSharedPtr()) {
        thread->Stop();
      }
      return;
    }
    std::call_once(m_join, [this] { Join(); });
  }

 private:
  std::once_flag m_start;
  std::once_flag m_join;
  std::thread::id m_threadId;
};

struct EpochReporterLifetime {
  EpochReporterLifetime() {
    // The owner's destructor must join before HAL's error cache is destroyed.
    wpi::hal::InitializeErrorReporting();
    owner = std::make_shared<EpochReporterOwner>();
    wpi::hal::RegisterDriverStationShutdownCallback(
        [weakOwner = std::weak_ptr{owner}] {
          if (auto owner = weakOwner.lock()) {
            owner->Shutdown();
          }
        });
  }

  ~EpochReporterLifetime() {
    // A shutdown callback can still hold another reference to the owner.
    owner->Shutdown();
  }

  std::shared_ptr<EpochReporterOwner> owner;
};

EpochReporterOwner& GetReporter() {
  static EpochReporterLifetime reporter;
  return *reporter.owner;
}
}  // namespace

void wpi::impl::ShutdownEpochReporter() {
  GetReporter().Shutdown();
}

Tracer::Tracer() {
  // Avoid starting a thread in a loop that has already overrun.
  GetReporter().Start();
  ResetTimer();
}

void Tracer::ResetTimer() {
  m_startTime = wpi::hal::monotonic_clock::now();
}

void Tracer::ClearEpochs() {
  ResetTimer();
  m_epochs.clear();
}

void Tracer::AddEpoch(std::string_view epochName) {
  auto currentTime = wpi::hal::monotonic_clock::now();
  m_epochs[epochName] = currentTime - m_startTime;
  m_startTime = currentTime;
}

bool Tracer::ShouldPrint() {
  auto now = wpi::hal::monotonic_clock::now();
  if (now - m_lastEpochsPrintTime <= MIN_PRINT_PERIOD) {
    return false;
  }
  m_lastEpochsPrintTime = now;
  return !m_epochs.empty();
}

void Tracer::PrintEpochs() {
  if (!ShouldPrint()) {
    return;
  }

  // The proxy holds the queue mutex. Copy only if there's room, so the
  // caller can immediately clear or destroy this tracer.
  auto reporter = GetReporter().GetThread();
  if (reporter && reporter->pending.size() < MAX_PENDING_REPORTS) {
    reporter->pending.push(m_epochs);
    reporter->m_cond.notify_one();
  }
}

void Tracer::PrintEpochs(wpi::util::raw_ostream& os) {
  if (ShouldPrint()) {
    FormatEpochs(os, m_epochs);
  }
}
