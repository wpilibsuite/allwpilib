// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/motor/PWMMotorController.hpp"

#include <optional>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "motorcontrol/TestPWMMotorController.hpp"
#include "wpi/hal/HAL.h"
#include "wpi/system/Errors.hpp"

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

TEST_CASE("PWMMotorControllerTest Refollow", "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};
  motor1.Follow(motor0);
  CHECK_NOTHROW(motor1.Follow(motor0));
}

TEST_CASE("PWMMotorControllerTest CannotFollowSelf", "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor{0};
  CHECK_THROWS_AS(motor.Follow(motor), RuntimeError);
}

TEST_CASE("PWMMotorControllerTest TwoMotorFollowerCycle",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};

  motor1.Follow(motor0);
  CHECK_THROWS_AS(motor0.Follow(motor1), RuntimeError);
}

TEST_CASE("PWMMotorControllerTest ThreeMotorFollowerCycle",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};
  TestPWMMotorController motor2{2};

  motor2.Follow(motor1);
  motor1.Follow(motor0);
  CHECK_THROWS_AS(motor0.Follow(motor2), RuntimeError);
}

TEST_CASE("PWMMotorControllerTest ThreeMotorFollowerSwitch",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};
  TestPWMMotorController motor2{2};

  motor1.Follow(motor0);
  motor2.Follow(motor1);

  CHECK_NOTHROW(motor2.Follow(motor0));
}

TEST_CASE("PWMMotorControllerTest FollowerChain", "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController motor0{0};
  TestPWMMotorController motor1{1};
  TestPWMMotorController motor2{2};

  motor1.Follow(motor0);
  motor2.Follow(motor1);

  motor0.SetThrottle(0.5);
  CHECK(motor1.GetThrottle() == motor0.GetThrottle());
  CHECK(motor2.GetThrottle() == motor0.GetThrottle());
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
    motor0.SetThrottle(1);
    CHECK(motor0.GetThrottle() == motor1.GetThrottle());
  }
  CHECK(motor1.GetThrottle() == 0);
  motor1.Unfollow();
}

TEST_CASE("PWMMotorControllerTest MoveConstructLeader", "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController follower{1};
  std::optional<TestPWMMotorController> leader{std::in_place, 0};
  follower.Follow(*leader);

  TestPWMMotorController movedLeader{std::move(*leader)};
  leader.reset();

  movedLeader.SetThrottle(0.5);
  CHECK(follower.GetThrottle() == movedLeader.GetThrottle());

  follower.Unfollow();
  movedLeader.SetThrottle(-0.5);
  CHECK(follower.GetThrottle() != movedLeader.GetThrottle());
}

TEST_CASE("PWMMotorControllerTest MoveConstructFollower",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController leader{0};
  std::optional<TestPWMMotorController> follower{std::in_place, 1};
  follower->Follow(leader);

  TestPWMMotorController movedFollower{std::move(*follower)};
  follower.reset();

  leader.SetThrottle(0.5);
  CHECK(movedFollower.GetThrottle() == leader.GetThrottle());
}

TEST_CASE("PWMMotorControllerTest MoveAssign", "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController oldLeader{0};
  TestPWMMotorController newLeader{1};
  TestPWMMotorController oldFollower{2};
  TestPWMMotorController newFollower{3};

  // x follows oldLeader and leads oldFollower
  TestPWMMotorController x{4};
  x.Follow(oldLeader);
  oldFollower.Follow(x);

  // y follows newLeader and leads newFollower
  std::optional<TestPWMMotorController> y{std::in_place, 5};
  y->Follow(newLeader);
  newFollower.Follow(*y);

  x = std::move(*y);
  std::optional<TestPWMMotorController> z{std::in_place, 4};
  // Ensure the moved-from controller is still valid
  *y = std::move(*z);
  z.reset();

  // x took over y's links
  newLeader.SetThrottle(0.5);
  CHECK(x.GetThrottle() == newLeader.GetThrottle());
  CHECK(newFollower.GetThrottle() == newLeader.GetThrottle());

  // x dropped its old links
  oldLeader.SetThrottle(-0.25);
  CHECK(x.GetThrottle() != oldLeader.GetThrottle());
  x.SetThrottle(0.75);
  CHECK(oldFollower.GetThrottle() != x.GetThrottle());

  // Old follower can still unfollow safely
  oldFollower.Unfollow();
}

TEST_CASE("PWMMotorControllerTest MoveAssignFreesChannel",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController x{4};
  TestPWMMotorController y{5};

  x = std::move(y);
  CHECK_NOTHROW(TestPWMMotorController{4});
}

TEST_CASE("PWMMotorControllerTest MoveConstructAndAssign",
          "[wpilibc][hardware]") {
  HAL_Initialize();

  TestPWMMotorController follower{1};
  std::optional<TestPWMMotorController> leader{std::in_place, 0};
  follower.Follow(*leader);

  TestPWMMotorController movedLeader{std::move(*leader)};
  TestPWMMotorController z{4};
  *leader = std::move(z);
  leader.reset();
}
}  // namespace wpi
