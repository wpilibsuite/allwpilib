// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace wpi::log {
class DataLogReaderThread;
}  // namespace wpi::log

namespace wpi::util {
class raw_ostream;
}  // namespace wpi::util

namespace dlt {

// Numeric indices sort in array order and remain distinct from map keys.
using CsvFieldPart = std::variant<std::string, size_t>;
using CsvFieldPath = std::vector<CsvFieldPart>;
using CsvFields = std::set<CsvFieldPath>;
using CsvFieldMap = std::unordered_map<std::string_view, CsvFields>;

struct CsvEntryFields {
  CsvFields paths;
  bool hasPlainValues = false;
};
using CsvFieldDiscovery = std::unordered_map<std::string_view, CsvEntryFields>;

/**
 * Gets the display label for a field name, map key or array index.
 *
 * @param part One component of a field path.
 * @return Label used in the Entries tree and CSV headers.
 */
std::string CsvFieldLabel(const CsvFieldPart& part);

/**
 * Finds the struct and protobuf fields observed in a fully indexed log.
 *
 * @param log Log with its schema databases populated.
 * @param cancel Optional flag to set to true to cancel the scan.
 * @return Observed field paths and whether each entry also has plain samples.
 *     Entry names refer to the log buffer, which must outlive the result.
 *     Empty if canceled.
 */
CsvFieldDiscovery DiscoverCsvFields(wpi::log::DataLogReaderThread& log,
                                    const std::atomic_bool* cancel = nullptr);

/**
 * Exports selected entries from a fully indexed log as CSV.
 *
 * @param log Log with its schema databases populated.
 * @param os Output stream.
 * @param names Selected entry names in column order for this file.
 * @param tableStyle True for a table, false for a list of changes.
 * @param timestampFuzziness Maximum time span of a table row in nanoseconds.
 * @param fields In table mode, selected paths for each expanded entry.
 *     Expanded entries skip plain samples. An empty set omits the entry.
 *     Other entries use a single column.
 */
void ExportCsvFile(wpi::log::DataLogReaderThread& log,
                   wpi::util::raw_ostream& os,
                   std::span<const std::string_view> names, bool tableStyle,
                   int64_t timestampFuzziness, CsvFieldMap fields = {});

}  // namespace dlt
