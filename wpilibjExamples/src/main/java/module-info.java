// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

/** Defines the WPILib Java example module and its required library dependencies. */
open module wpilib.examples {
  requires org.opencv;
  requires wpilib;
  requires wpilib.apriltag;
  requires wpilib.cameraserver;
  requires wpilib.command2;
  requires wpilib.command3;
  requires wpilib.cscore;
  requires wpilib.drivers;
  requires wpilib.epilogue;
  requires wpilib.gamefields;
  requires wpilib.hal;
  requires wpilib.net;
  requires wpilib.ntcore;
  requires wpilib.romi;
  requires wpilib.xrp;

  provides org.wpilib.epilogue.EpilogueService with
      org.wpilib.templates.commandv3skeleton.Robot_EpilogueService,
      org.wpilib.examples.rapidreactcommandbot.Robot_EpilogueService,
      org.wpilib.examples.rebuiltcmdv3.Robot_EpilogueService;
}
