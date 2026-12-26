// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/Logger.hpp"

#include <format>
#include <iterator>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

using namespace wpi::util;

Logger::Logger(const Logger& other) {
  std::shared_ptr<LogFunc> func;
  {
    std::scoped_lock lock{other.m_mutex};
    func = other.m_func;
    m_min_level = other.min_level();
  }
  // Copying a user-provided callable can itself log.
  if (func) {
    m_func = std::make_shared<LogFunc>(*func);
  }
}

Logger::Logger(Logger&& other) noexcept {
  std::scoped_lock lock{other.m_mutex};
  m_func = std::move(other.m_func);
  m_min_level = other.min_level();
}

Logger& Logger::operator=(const Logger& other) {
  if (this != &other) {
    *this = Logger{other};
  }
  return *this;
}

Logger& Logger::operator=(Logger&& other) noexcept {
  if (this != &other) {
    // Destroy the replaced callback after releasing both locks.
    std::shared_ptr<LogFunc> old;
    std::scoped_lock lock{m_mutex, other.m_mutex};
    old = std::move(m_func);
    m_func = std::move(other.m_func);
    m_min_level = other.min_level();
  }
  return *this;
}

void Logger::SetLogger(LogFunc func) {
  auto next = func ? std::make_shared<LogFunc>(std::move(func)) : nullptr;
  std::scoped_lock lock{m_mutex};
  m_func.swap(next);
}

bool Logger::HasLogger() const {
  std::scoped_lock lock{m_mutex};
  return m_func != nullptr;
}

std::shared_ptr<Logger::LogFunc> Logger::GetLogger(unsigned int level) const {
  std::scoped_lock lock{m_mutex};
  return level >= min_level() ? m_func : nullptr;
}

void Logger::DoLog(unsigned int level, const char* file, unsigned int line,
                   const char* msg) {
  if (auto func = GetLogger(level)) {
    (*func)(level, file, line, msg);
  }
}

void Logger::LogV(unsigned int level, const char* file, unsigned int line,
                  std::string_view format, std::format_args args) {
  auto func = GetLogger(level);
  if (!func) {
    return;
  }
  std::vector<char> out;
  std::vformat_to(std::back_inserter(out), format, args);
  out.push_back('\0');
  (*func)(level, file, line, out.data());
}
