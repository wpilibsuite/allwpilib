// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <string_view>

#include "wpi/util/UsageReporting.h"
#include "wpi/util/string.hpp"

namespace wpi::util {

/**
 * Reports usage of a resource of interest. Repeated calls for the same
 * resource name replace the previous report.
 *
 * @param resource the used resource name; convention is to suffix with
 *                 "[instanceNum]" for multiple instances of the same resource
 * @param data arbitrary associated data string
 */
inline void ReportUsage(std::string_view resource, std::string_view data) {
  WPI_String resourceStr = wpi::util::make_string(resource);
  WPI_String dataStr = wpi::util::make_string(data);
  WPI_ReportUsage(&resourceStr, &dataStr);
}

/**
 * Reports usage of a resource of interest. Repeated calls for the same
 * resource name replace the previous report.
 *
 * @param resource the used resource name
 * @param instanceNumber an index that identifies the resource instance
 * @param data arbitrary associated data string
 */
void ReportUsage(std::string_view resource, int32_t instanceNumber,
                 std::string_view data);

/**
 * Reports an additional programming language under "Language/Extra". Call this
 * from the robot constructor. Repeated calls replace only the additional
 * language, leaving the startup language unchanged.
 *
 * @param language the language name, for example "Rust". Empty names are
 *                 ignored.
 */
void ReportAdditionalLanguage(std::string_view language);

/**
 * Sets the implementation used by ReportUsage().
 *
 * @param func function called by ReportUsage(); pass nullptr to restore the
 *             default no-op implementation
 */
void SetReportUsageImpl(WPI_ReportUsageImpl func);

}  // namespace wpi::util
