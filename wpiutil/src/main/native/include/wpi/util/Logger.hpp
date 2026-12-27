// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <atomic>
#include <format>
#include <functional>
#include <memory>
#include <utility>

#include "wpi/util/mutex.hpp"

namespace wpi::util {

enum LogLevel {
  WPI_LOG_CRITICAL = 50,
  WPI_LOG_ERROR = 40,
  WPI_LOG_WARNING = 30,
  WPI_LOG_INFO = 20,
  WPI_LOG_DEBUG = 10,
  WPI_LOG_DEBUG1 = 9,
  WPI_LOG_DEBUG2 = 8,
  WPI_LOG_DEBUG3 = 7,
  WPI_LOG_DEBUG4 = 6
};

/**
 * A logger with a replaceable callback and a minimum logging level.
 *
 * Copies share the installed callback and its captured state. Replacing the
 * callback or changing the minimum level affects only that logger.
 */
class Logger {
 public:
  using LogFunc = std::function<void(unsigned int level, const char* file,
                                     unsigned int line, const char* msg)>;

  Logger() = default;
  explicit Logger(LogFunc func) : Logger(std::move(func), WPI_LOG_INFO) {}
  Logger(LogFunc func, unsigned int min_level)
      : m_func(func ? std::make_shared<LogFunc>(std::move(func)) : nullptr),
        m_min_level(min_level) {}

  /**
   * Copies the minimum level and shares the callback with another logger.
   *
   * @param other Logger to copy.
   */
  Logger(const Logger& other);

  /**
   * Moves a logger, leaving the source without a callback.
   *
   * @param other Logger to move from.
   */
  Logger(Logger&& other) noexcept;

  /**
   * Copies the minimum level and shares the callback with another logger.
   *
   * @param other Logger to copy.
   * @return This logger.
   */
  Logger& operator=(const Logger& other);

  /**
   * Transfers the callback and minimum level from another logger.
   *
   * @param other Logger to move from.
   * @return This logger.
   */
  Logger& operator=(Logger&& other) noexcept;

  /**
   * Replaces the callback without interrupting calls already in progress.
   * Multiple threads, including calls through logger copies, can invoke the
   * same callback concurrently. The callback must synchronize access to mutable
   * state.
   *
   * @param func Callback to invoke, or null to disable logging.
   */
  void SetLogger(LogFunc func);

  void set_min_level(unsigned int level) { m_min_level = level; }
  unsigned int min_level() const { return m_min_level; }

  void DoLog(unsigned int level, const char* file, unsigned int line,
             const char* msg);

  void LogV(unsigned int level, const char* file, unsigned int line,
            std::string_view format, std::format_args args);

  template <typename... Args>
  void Log(unsigned int level, const char* file, unsigned int line,
           std::string_view format, Args&&... args) {
    if (level >= min_level()) {
      LogV(level, file, line, format, std::make_format_args(args...));
    }
  }

  /** Returns whether a callback is installed. */
  bool HasLogger() const;

 private:
  std::shared_ptr<LogFunc> GetLogger(unsigned int level) const;

  mutable wpi::util::mutex m_mutex;
  std::shared_ptr<LogFunc> m_func;
  std::atomic<unsigned int> m_min_level{WPI_LOG_INFO};
};

// C++20 relaxed the number of arguments to variadics, but Apple Clang's
// warnings haven't caught up yet: https://stackoverflow.com/a/67996331
#ifdef __clang__
#pragma clang diagnostic ignored "-Wgnu-zero-variadic-macro-arguments"
#endif

#define WPI_LOG(logger_inst, level, format, ...)                            \
  if (level >= (logger_inst).min_level() && (logger_inst).HasLogger()) {    \
    (logger_inst)                                                           \
        .Log(level, __FILE__, __LINE__, format __VA_OPT__(, ) __VA_ARGS__); \
  }

#define WPI_ERROR(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_ERROR, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_WARNING(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_WARNING, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_INFO(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_INFO, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_DEBUG(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_DEBUG, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_DEBUG1(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_DEBUG1, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_DEBUG2(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_DEBUG2, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_DEBUG3(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_DEBUG3, format __VA_OPT__(, ) __VA_ARGS__)
#define WPI_DEBUG4(inst, format, ...) \
  WPI_LOG(inst, ::wpi::util::WPI_LOG_DEBUG4, format __VA_OPT__(, ) __VA_ARGS__)

}  // namespace wpi::util
