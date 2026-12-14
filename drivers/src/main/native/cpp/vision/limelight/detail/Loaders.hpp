// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "wpi/system/Filesystem.hpp"

namespace wpi::limelight::detail {

/** Size cap for a pipeline configuration override, in bytes. Mirrored as
 *  Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES. */
inline constexpr size_t kMaxPipelineConfigurationOverrideBytes = 4096;

/** Size cap for a shared field map, in bytes. Mirrored as
 *  Limelight::MAX_SHARED_MAP_BYTES. */
inline constexpr size_t kMaxSharedMapBytes = 262144;

inline bool EndsWithIgnoreCase(std::string_view text, std::string_view suffix) {
  if (suffix.size() > text.size()) {
    return false;
  }
  std::string_view tail = text.substr(text.size() - suffix.size());
  for (size_t i = 0; i < suffix.size(); i++) {
    if (std::tolower(static_cast<unsigned char>(tail[i])) !=
        std::tolower(static_cast<unsigned char>(suffix[i]))) {
      return false;
    }
  }
  return true;
}

inline std::string ReadFileForNT(const std::filesystem::path& path,
                                 size_t maxBytes, const char* what) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    throw std::runtime_error(std::string{"Could not read "} + what + " file " +
                             path.string());
  }
  uintmax_t fileSize = std::filesystem::file_size(path, ec);
  if (!ec && fileSize > maxBytes) {
    throw std::invalid_argument(std::string{what} + " exceeds " +
                                std::to_string(maxBytes) + " bytes");
  }
  std::ifstream file{path, std::ios::binary};
  if (!file) {
    throw std::runtime_error(std::string{"Could not read "} + what + " file " +
                             path.string());
  }
  std::string contents{std::istreambuf_iterator<char>{file},
                       std::istreambuf_iterator<char>{}};
  if (file.bad() || (!file.eof() && file.fail())) {
    throw std::runtime_error(std::string{"Could not read "} + what + " file " +
                             path.string());
  }
  return contents;
}

inline std::string ReadDeployFileForNT(std::string_view deployRelativePath,
                                       std::string_view extension,
                                       size_t maxBytes, const char* what) {
  std::string name{deployRelativePath};
  if (!EndsWithIgnoreCase(name, extension)) {
    name.append(extension);
  }
  std::filesystem::path relative{name};
  if (relative.is_absolute()) {
    throw std::invalid_argument(
        std::string{what} +
        " path must be relative to the deploy directory: " + name);
  }
  return ReadFileForNT(
      std::filesystem::path{wpi::filesystem::GetDeployDirectory()} / relative,
      maxBytes, what);
}

}  // namespace wpi::limelight::detail
