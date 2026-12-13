// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "RejectionFlags.hpp"
#include "wpi/datalog/DataLog.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimate.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateConfig.hpp"
#include "wpi/nt/IntegerTopic.hpp"
#include "wpi/nt/NetworkTable.hpp"

namespace wpi::limelight::detail {

class PoseCountsTelemetry {
 public:
  explicit PoseCountsTelemetry(wpi::nt::NetworkTable& telemetryTable)
      : m_useNt(true) {
    std::shared_ptr<wpi::nt::NetworkTable> countsTable =
        telemetryTable.GetSubTable("counts");
    m_processed = countsTable->GetIntegerTopic("processed").Publish();
    m_accepted = countsTable->GetIntegerTopic("accepted").Publish();
    m_rejected = countsTable->GetIntegerTopic("rejected").Publish();
    m_processed.Set(0);
    m_accepted.Set(0);
    m_rejected.Set(0);
    for (size_t i = 0; i < kRejectionFlags.size(); i++) {
      m_rejectionCounts[i] =
          countsTable->GetIntegerTopic(std::string{kRejectionNames[i]})
              .Publish();
      m_rejectionCounts[i].Set(0);
    }
  }

  PoseCountsTelemetry(wpi::log::DataLog& log, std::string_view telemetryRoot,
                      const std::string& cameraName)
      : m_useNt(false) {
    std::string prefix =
        "/" + std::string{telemetryRoot} + "/" + cameraName + "/counts/";
    m_processedLog.emplace(log, prefix + "processed");
    m_acceptedLog.emplace(log, prefix + "accepted");
    m_rejectedLog.emplace(log, prefix + "rejected");
    m_processedLog->Update(0);
    m_acceptedLog->Update(0);
    m_rejectedLog->Update(0);
    for (size_t i = 0; i < kRejectionFlags.size(); i++) {
      m_rejectionCountsLog[i].emplace(log,
                                      prefix + std::string{kRejectionNames[i]});
      m_rejectionCountsLog[i]->Update(0);
    }
  }

  void Count(const PoseEstimate& estimate) {
    if (m_useNt) {
      m_processed.Set(++m_processedTotal);
      if (estimate.IsValid()) {
        m_accepted.Set(++m_acceptedTotal);
        return;
      }
      m_rejected.Set(++m_rejectedTotal);
      for (size_t i = 0; i < kRejectionFlags.size(); i++) {
        if ((estimate.rejectionFlags & kRejectionFlags[i]) != 0) {
          m_rejectionCounts[i].Set(++m_rejectionTotals[i]);
        }
      }
    } else {
      m_processedLog->Update(++m_processedTotal);
      if (estimate.IsValid()) {
        m_acceptedLog->Update(++m_acceptedTotal);
        return;
      }
      m_rejectedLog->Update(++m_rejectedTotal);
      for (size_t i = 0; i < kRejectionFlags.size(); i++) {
        if ((estimate.rejectionFlags & kRejectionFlags[i]) != 0) {
          m_rejectionCountsLog[i]->Update(++m_rejectionTotals[i]);
        }
      }
    }
  }

 private:
  bool m_useNt;
  wpi::nt::IntegerPublisher m_processed;
  wpi::nt::IntegerPublisher m_accepted;
  wpi::nt::IntegerPublisher m_rejected;
  std::array<wpi::nt::IntegerPublisher, kRejectionFlags.size()>
      m_rejectionCounts;

  std::optional<wpi::log::IntegerLogEntry> m_processedLog;
  std::optional<wpi::log::IntegerLogEntry> m_acceptedLog;
  std::optional<wpi::log::IntegerLogEntry> m_rejectedLog;
  std::array<std::optional<wpi::log::IntegerLogEntry>, kRejectionFlags.size()>
      m_rejectionCountsLog;

  std::array<int64_t, kRejectionFlags.size()> m_rejectionTotals{};
  int64_t m_processedTotal = 0;
  int64_t m_acceptedTotal = 0;
  int64_t m_rejectedTotal = 0;
};

}  // namespace wpi::limelight::detail
