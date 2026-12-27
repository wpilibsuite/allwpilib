// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <concepts>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "wpi/framework/RobotBase.hpp"
#include "wpi/hal/DriverStationTypes.hpp"
#include "wpi/internal/PeriodicPriorityQueue.hpp"
#include "wpi/opmode/OpMode.hpp"
#include "wpi/system/Watchdog.hpp"
#include "wpi/units/frequency.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/Alert.hpp"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::util {
class Color;
}  // namespace wpi::util

namespace wpi {

using RobotMode = wpi::hal::RobotMode;

/**
 * Handles a lifecycle event of an opmode run by an OpModeRobot.
 *
 * Handlers are registered with OpModeRobotBase::AddOpModeSelectListener(),
 * AddOpModeStartListener(), AddOpModeStopListener(), and
 * AddOpModeCloseListener().
 *
 * Handlers run synchronously on the robot loop thread, so they should return
 * quickly.
 *
 * The first argument is the name the opmode was registered under, and the
 * second is the opmode the event applies to.
 */
using OpModeEventHandler = std::function<void(std::string_view, OpMode&)>;

namespace detail {
template <typename T>
concept OpModeDerived = std::derived_from<T, OpMode>;
template <typename T>
concept NoArgOpMode = std::constructible_from<T> && OpModeDerived<T>;
template <typename T, typename R>
concept OneArgOpMode = std::constructible_from<T, R&> && OpModeDerived<T>;
}  // namespace detail

/**
 * Concept indicating a class is derived from OpMode and has either a
 * no-argument constructor or a constructor that accepts R&.
 *
 * @tparam T opmode class
 * @tparam R robot class
 */
template <typename T, typename R>
concept ConstructibleOpMode =
    detail::NoArgOpMode<T> || detail::OneArgOpMode<T, R>;

/**
 * OpModeRobotBase is the non-templated base class for OpModeRobot. Users should
 * generally prefer using OpModeRobot instead of this class.
 *
 * Opmodes are constructed when selected on the driver station, and destroyed
 * when the robot is disabled after being enabled or a different opmode is
 * selected. When no opmode is selected, NonePeriodic() is called. The
 * DriverStationConnected() function is called the first time the driver station
 * connects to the robot.
 *
 * Every period, the robot's loop function runs first, calling these in order:
 *
 * 1. DisabledPeriodic(), only while disabled
 * 2. DisabledPeriodic() of the selected opmode, only while disabled
 * 3. EnabledPeriodic(), only while enabled with an active opmode
 * 4. Periodic() of the active opmode, only while enabled
 * 5. NonePeriodic(), only when no opmode is selected
 * 6. RobotPeriodic()
 * 7. SimulationPeriodic(), only in simulation
 *
 * The opmode's Start() runs before EnabledPeriodic() and the opmode's
 * Periodic() in that same first enabled loop. Additional callbacks from
 * AddPeriodic() or the opmode run on their own schedules and do not necessarily
 * run before the first opmode Periodic(). The robot watchdog covers the
 * combined robot and opmode workload in the main loop.
 *
 * One exception to the list above: if an opmode is selected while the robot is
 * already enabled, its DisabledPeriodic() is called once, right after
 * construction and before Start(), even though the robot is not disabled. That
 * call happens before RobotPeriodic() in that loop.
 */
class OpModeRobotBase : public RobotBase {
 public:
  using OpModeFactory = std::function<std::unique_ptr<OpMode>()>;

  /// Default loop period.
  static constexpr auto DEFAULT_PERIOD = 20_ms;

  /**
   * Provide an alternate "main loop" via StartCompetition().
   */
  void StartCompetition() override;

  /**
   * Ends the main loop in StartCompetition().
   */
  void EndCompetition() override;

  /**
   * Constructor.
   *
   * @param period The period of the robot loop function.
   */
  explicit OpModeRobotBase(wpi::units::second_t period);

  /**
   * Constructor.
   *
   * @param frequency The frequency of the robot loop function.
   */
  explicit OpModeRobotBase(wpi::units::hertz_t frequency);

  /**
   * Constructor for an OpModeRobot with a default loop time of 0.02 seconds.
   */
  explicit OpModeRobotBase();

  OpModeRobotBase(OpModeRobotBase&&) = delete;
  OpModeRobotBase& operator=(OpModeRobotBase&&) = delete;

  /**
   * Code that needs to know the DS state should go here.
   *
   * Users should override this method for initialization that needs to occur
   * after the DS is connected, such as needing the alliance information.
   */
  virtual void DriverStationConnected() {}

  /**
   * Function called periodically every loop, regardless of enabled state or
   * OpMode selection.
   *
   * Runs after DisabledPeriodic(), the opmode's DisabledPeriodic(),
   * EnabledPeriodic(), the enabled opmode's Periodic(), and NonePeriodic(),
   * and before SimulationPeriodic().
   */
  virtual void RobotPeriodic() {}

  /**
   * Function called once during robot initialization in simulation.
   */
  virtual void SimulationStart() {}

  /**
   * Function called periodically in simulation.
   *
   * Runs after RobotPeriodic().
   */
  virtual void SimulationPeriodic() {}

  /**
   * Function called each time disabled mode starts.
   */
  virtual void DisabledStart() {}

  /**
   * Function called periodically while the robot is disabled.
   *
   * Runs first in the loop, before the selected opmode's DisabledPeriodic(),
   * NonePeriodic(), and RobotPeriodic(). Never runs while enabled.
   */
  virtual void DisabledPeriodic() {}

  /**
   * Function called each time disabled mode ends.
   */
  virtual void DisabledEnd() {}

  /**
   * Function called periodically anytime when no opmode is selected, including
   * when the Driver Station is disconnected.
   *
   * Runs after DisabledPeriodic() and before RobotPeriodic().
   */
  virtual void NonePeriodic() {}

  /**
   * Function called periodically while the robot is enabled and there is a
   * current opmode.
   *
   * Runs immediately before the active opmode's Periodic(), which runs before
   * RobotPeriodic(). Never runs while disabled or without an active opmode.
   */
  virtual void EnabledPeriodic() {}

  /**
   * Add a callback to run at a specific period with a starting time offset.
   *
   * This callback will be registered with the framework immediately when this
   * method is called and will begin executing as soon as it is registered.
   *
   * @param callback The callback to run.
   * @param period   The period at which to run the callback.
   * @param offset   The offset from the common starting time. This is useful
   *                 for scheduling a callback in a different timeslot relative
   *                 to OpModeRobot.
   */
  void AddPeriodic(std::function<void()> callback, wpi::units::second_t period,
                   wpi::units::second_t offset = 0_s);

  /**
   * Registers a handler that runs after an opmode has been selected on the
   * Driver Station and constructed, before it is started. This runs once per
   * selection, whether or not the robot is enabled.
   *
   * Handlers run in registration order.
   *
   * @param handler The handler to register.
   * @param notifyImmediately If true and an opmode is already selected, the
   *     handler is also called synchronously during registration for that
   *     opmode. This lets a handler registered after selection (for example,
   *     from a periodic method) still observe the current opmode.
   * @return An ID that can be passed to RemoveListener().
   */
  int AddOpModeSelectListener(OpModeEventHandler handler,
                              bool notifyImmediately = false);

  /**
   * Registers a handler that runs after the opmode's Start() has run, when the
   * robot is enabled with the opmode selected.
   *
   * Handlers run in registration order.
   *
   * @param handler The handler to register.
   * @param notifyImmediately If true and the current opmode has already been
   *     started, the handler is also called synchronously during registration
   *     for that opmode.
   * @return An ID that can be passed to RemoveListener().
   */
  int AddOpModeStartListener(OpModeEventHandler handler,
                             bool notifyImmediately = false);

  /**
   * Registers a handler that runs before the opmode's End() runs. This is only
   * called for opmodes that were started.
   *
   * Handlers run in reverse registration order.
   *
   * @param handler The handler to register.
   * @return An ID that can be passed to RemoveListener().
   */
  int AddOpModeStopListener(OpModeEventHandler handler);

  /**
   * Registers a handler that runs before the opmode is destroyed. This is
   * called for every opmode that was constructed, including ones that were
   * selected but never started.
   *
   * Handlers run in reverse registration order.
   *
   * @param handler The handler to register.
   * @return An ID that can be passed to RemoveListener().
   */
  int AddOpModeCloseListener(OpModeEventHandler handler);

  /**
   * Removes a handler registered with one of the Add*Listener methods. Does
   * nothing if the ID is not registered.
   *
   * @param id The ID returned when the handler was registered.
   */
  void RemoveListener(int id);

  /**
   * Gets time period between calls to Periodic() functions.
   */
  wpi::units::second_t GetPeriod() const { return m_period; }

  /**
   * Prints list of epochs added so far and their times.
   */
  void PrintWatchdogEpochs();

  /**
   * Return the system clock time in nanoseconds for the start of the current
   * periodic loop. This is in the same time base as
   * Timer.getMonotonicTimeStamp(), but is stable through a loop. It is updated
   * at the beginning of every periodic callback (including the normal periodic
   * loop).
   *
   * @return Robot running time in nanoseconds, as of the start of the current
   * periodic function.
   */
  wpi::units::nanosecond_t GetLoopStartTime() const {
    return m_callbacks.GetLoopStartTime();
  }

  /**
   * Adds an operating mode option using a factory function that creates the
   * opmode. It's necessary to call PublishOpModes() to make the added modes
   * visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param textColor text color
   * @param backgroundColor background color
   * @param factory factory function
   */
  void AddOpModeFactory(RobotMode mode, std::string_view name,
                        std::string_view group, std::string_view description,
                        const wpi::util::Color& textColor,
                        const wpi::util::Color& backgroundColor,
                        OpModeFactory factory);

  /**
   * Adds an operating mode option using a factory function that creates the
   * opmode. It's necessary to call PublishOpModes() to make the added modes
   * visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param factory factory function
   */
  void AddOpModeFactory(RobotMode mode, std::string_view name,
                        std::string_view group, std::string_view description,
                        OpModeFactory factory);

  /**
   * Adds an operating mode option using a factory function that creates the
   * opmode. It's necessary to call PublishOpModes() to make the added modes
   * visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param factory factory function
   */
  void AddOpModeFactory(RobotMode mode, std::string_view name,
                        OpModeFactory factory);

  /**
   * Removes an operating mode option. It's necessary to call PublishOpModes()
   * to make the removed mode no longer visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   */
  void RemoveOpMode(RobotMode mode, std::string_view name);

  /**
   * Publishes the operating mode options to the driver station.
   */
  void PublishOpModes();

  /**
   * Clears all operating mode options and publishes an empty list to the driver
   * station.
   */
  void ClearOpModes();

 protected:
  /**
   * Main robot loop function. Handles disabled mode logic.
   */
  void LoopFunc();

  /**
   * Starts the current OpMode, registering its periodic callback and calling
   * Start(). Does nothing if there is no current OpMode or it is already
   * started.
   */
  void StartCurrentOpMode();

  /**
   * Ends the current OpMode, cleaning up callbacks and resetting state.
   */
  void EndCurrentOpMode();

 private:
  struct OpModeData {
    std::string name;
    OpModeFactory factory;
  };

  wpi::util::DenseMap<int64_t, OpModeData> m_opModes;
  wpi::util::mutex m_opModeMutex;

  wpi::internal::PeriodicPriorityQueue m_callbacks;
  HAL_NotifierHandle m_notifier;
  wpi::units::second_t m_period;
  std::chrono::nanoseconds m_startTime;
  wpi::util::Alert m_loopOverrunAlert;
  Watchdog m_watchdog;
  wpi::util::Alert m_opModePeriodicOverrunAlert;
  Watchdog m_opModeWatchdog;

  // OpMode lifecycle state
  int64_t m_lastModeId = -1;
  bool m_calledDriverStationConnected = false;
  // Empty until the first loop, so that DisabledStart() runs on startup
  std::optional<RobotMode> m_lastMode;
  std::shared_ptr<OpMode> m_currentOpMode;
  std::string m_currentOpModeName;
  std::vector<wpi::internal::PeriodicPriorityQueue::Callback>
      m_activeOpModeCallbacks;
  bool m_opModeStarted = false;
  bool m_selectListenersNotified = false;
  bool m_startListenersNotified = false;
  // Keyed by listener ID. IDs only increase, so key order is registration
  // order.
  int m_nextListenerId = 1;

  std::map<int, std::shared_ptr<OpModeEventHandler>> m_selectListeners;
  std::map<int, std::shared_ptr<OpModeEventHandler>> m_startListeners;
  std::map<int, std::shared_ptr<OpModeEventHandler>> m_stopListeners;
  std::map<int, std::shared_ptr<OpModeEventHandler>> m_closeListeners;
};

/**
 * OpModeRobot implements the opmode-based robot program framework.
 *
 * The OpModeRobot class is intended to be subclassed by a user creating a robot
 * program. Users must provide their derived class as a template parameter to
 * this class.
 *
 * Opmodes are constructed when selected on the driver station, and destroyed
 * when the robot is disabled after being enabled or a different opmode is
 * selected. When no opmode is selected, NonePeriodic() is called. The
 * DriverStationConnected() function is called the first time the driver station
 * connects to the robot.
 *
 * @tparam Derived derived class
 */
template <typename Derived>
class OpModeRobot : public OpModeRobotBase {
 public:
  /**
   * Constructor.
   *
   * @param period The period of the robot loop function.
   */
  explicit OpModeRobot(wpi::units::second_t period) : OpModeRobotBase{period} {}

  /**
   * Constructor.
   *
   * @param frequency The frequency of the robot loop function.
   */
  explicit OpModeRobot(wpi::units::hertz_t frequency)
      : OpModeRobotBase{frequency} {}

  /**
   * Constructor for an OpModeRobot with a default loop time of 0.02 seconds.
   */
  explicit OpModeRobot() : OpModeRobotBase{} {}

  /**
   * Adds an operating mode option. It's necessary to call PublishOpModes() to
   * make the added modes visible to the driver station.
   *
   * @tparam T opmode class; must be a public, non-abstract subclass of OpMode
   * with a public constructor that either takes no arguments or accepts a
   * single argument of this class's type (the latter is preferred).
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param textColor text color
   * @param backgroundColor background color
   */
  template <ConstructibleOpMode<Derived> T>
  void AddOpMode(RobotMode mode, std::string_view name, std::string_view group,
                 std::string_view description,
                 const wpi::util::Color& textColor,
                 const wpi::util::Color& backgroundColor) {
    if constexpr (detail::OneArgOpMode<T, Derived>) {
      AddOpModeFactory(
          mode, name, group, description, textColor, backgroundColor,
          [this] { return std::make_unique<T>(*static_cast<Derived*>(this)); });
    } else if constexpr (detail::NoArgOpMode<T>) {
      AddOpModeFactory(mode, name, group, description, textColor,
                       backgroundColor, [] { return std::make_unique<T>(); });
    }
  }

  /**
   * Adds an operating mode option. It's necessary to call PublishOpModes() to
   * make the added modes visible to the driver station.
   *
   * @tparam T opmode class; must be a public, non-abstract subclass of OpMode
   * with a public constructor that either takes no arguments or accepts a
   * single argument of this class's type (the latter is preferred).
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   */
  template <ConstructibleOpMode<Derived> T>
  void AddOpMode(RobotMode mode, std::string_view name,
                 std::string_view group = {},
                 std::string_view description = {}) {
    if constexpr (detail::OneArgOpMode<T, Derived>) {
      AddOpModeFactory(mode, name, group, description, [this] {
        return std::make_unique<T>(*static_cast<Derived*>(this));
      });
    } else if constexpr (detail::NoArgOpMode<T>) {
      AddOpModeFactory(mode, name, group, description,
                       [] { return std::make_unique<T>(); });
    }
  }
};

}  // namespace wpi
