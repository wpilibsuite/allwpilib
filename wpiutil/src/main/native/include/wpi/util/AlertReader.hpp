// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string_view>

#include "wpi/util/AlertReader.h"

namespace wpi::util::detail {

/**
 * Allocates space for a batch of events.
 *
 * @param result Cleared result that will own the events
 * @param count Number of slots to reserve
 * @return True on success
 */
bool AllocateAlertEvents(WPI_AlertEvents& result, size_t count);

/**
 * Copies an observation into the next reserved slot.
 *
 * @param result Result with at least one unused slot
 * @param kind Event kind
 * @param timestamp Event time in nanoseconds
 * @param key Opaque producer identity
 * @param group Alert group
 * @param id Alert identifier within the group and level
 * @param text Alert text
 * @param activeStartTime Producer activation time, or zero if inactive
 * @param level Producer severity
 * @param fields Observation field presence flags
 * @return True on success. Allocation failure frees and clears the result.
 */
bool AppendAlertEvent(WPI_AlertEvents& result, int32_t kind, int64_t timestamp,
                      std::string_view key, std::string_view group,
                      std::string_view id, std::string_view text,
                      int64_t activeStartTime, int32_t level, uint32_t fields);

}  // namespace wpi::util::detail
