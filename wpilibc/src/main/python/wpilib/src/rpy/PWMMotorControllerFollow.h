// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <semiwrap.h>

#include "wpi/hardware/motor/PWMMotorController.hpp"

namespace rpy {

/**
 * Python references for PWMMotorController follower relationships.
 *
 * A leader must keep its followers alive, but py::keep_alive can't be undone,
 * so it would keep a follower alive after Unfollow() and create a permanent
 * reference cycle if the two later swapped roles. Instead, this maps each
 * follower to a weak reference to its current leader. The entry holds a strong
 * reference to the follower and is removed when the follower unfollows or the
 * leader is garbage collected.
 */
inline py::dict& PWMMotorControllerFollowers() {
  // Leaked so it isn't destroyed after the interpreter shuts down
  static auto* followers = new py::dict();
  return *followers;
}

/**
 * Makes follower follow leader and keeps follower alive while leader is alive.
 */
inline void PWMMotorControllerFollow(wpi::PWMMotorController& follower,
                                     wpi::PWMMotorController& leader) {
  py::object pyFollower =
      py::cast(&follower, py::return_value_policy::reference);
  py::object pyLeader = py::cast(&leader, py::return_value_policy::reference);

  follower.Follow(leader);

  // Drop the follower's reference when the leader is garbage collected, unless
  // the follower has since unfollowed or followed another leader
  auto onLeaderCollected = py::cpp_function([pyFollower](py::handle ref) {
    auto& followers = PWMMotorControllerFollowers();
    if (PyDict_GetItem(followers.ptr(), pyFollower.ptr()) == ref.ptr()) {
      PyDict_DelItem(followers.ptr(), pyFollower.ptr());
    }
  });
  PWMMotorControllerFollowers()[pyFollower] =
      py::weakref(pyLeader, onLeaderCollected);
}

/**
 * Makes follower stop following its leader and releases the leader's reference
 * to it.
 */
inline void PWMMotorControllerUnfollow(wpi::PWMMotorController& follower) {
  follower.Unfollow();

  py::object pyFollower =
      py::cast(&follower, py::return_value_policy::reference);
  auto& followers = PWMMotorControllerFollowers();
  if (followers.contains(pyFollower)) {
    PyDict_DelItem(followers.ptr(), pyFollower.ptr());
  }
}

}  // namespace rpy
