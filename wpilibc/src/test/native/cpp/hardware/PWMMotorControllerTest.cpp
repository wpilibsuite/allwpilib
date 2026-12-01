// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/motor/PWMMotorController.hpp"

#include <catch2/catch_test_macros.hpp>

#include "motorcontrol/TestPWMMotorController.hpp"
#include "wpi/hal/HAL.h"

namespace wpi {
TEST_CASE("PWMMotorControllerTest Follower", "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};

  motor1.Follow(motor0);
  motor0.SetThrottle(0.5);
  CHECK(motor1.GetThrottle() == motor0.GetThrottle());

  motor1.Unfollow();
  motor0.SetThrottle(-0.5);
  CHECK(motor1.GetThrottle() != motor0.GetThrottle());

  // Second Unfollow() is a no-op
  motor1.Unfollow();
}

TEST_CASE("PWMMotorControllerTest FollowerSwitchesLeaders",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};
  TestPWMMotorController motor2{2};

  motor2.Follow(motor0);
  motor2.Follow(motor1);

  motor1.SetThrottle(0.5);
  motor0.SetThrottle(-0.5);
  CHECK(motor2.GetThrottle() == motor1.GetThrottle());

  // Following the same leader twice only registers once; destroying motor2
  // must leave no dangling pointer in motor0 or motor1
  motor2.Follow(motor1);
}

TEST_CASE("PWMMotorControllerTest UnfollowThenLeaderDestroyed",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor1{1};
  {
    TestPWMMotorController motor0{0};
    motor1.Follow(motor0);
    motor1.Unfollow();
  }
  // motor1's destructor must not touch the destroyed leader
}

TEST_CASE("PWMMotorControllerTest LeaderDestroyedBeforeFollower",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor1{1};
  {
    TestPWMMotorController motor0{0};
    motor1.Follow(motor0);
  }
  motor1.Unfollow();
}
}  // namespace wpi
