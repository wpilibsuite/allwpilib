// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.trajectory;

import io.avaje.jsonb.Json;
import io.avaje.jsonb.Jsonb;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.util.List;
import java.util.stream.Stream;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Transform2d;
import org.wpilib.math.kinematics.ChassisAccelerations;
import org.wpilib.math.kinematics.ChassisVelocities;
import org.wpilib.math.kinematics.DifferentialDriveKinematics;
import org.wpilib.math.linalg.Matrix;
import org.wpilib.math.linalg.VecBuilder;
import org.wpilib.math.linalg.Vector;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.numbers.N3;
import org.wpilib.math.numbers.N6;
import org.wpilib.math.system.NumericalIntegration;
import org.wpilib.math.trajectory.proto.DifferentialTrajectoryProto;
import org.wpilib.math.util.MathUtil;
import org.wpilib.util.UsageReporting;

/** A trajectory for differential drive robots with drivetrain-specific interpolation. */
@Json
public class DifferentialTrajectory extends Trajectory<DifferentialSample> {
  private static int instances;

  /** Base proto for serialization. */
  public static final DifferentialTrajectoryProto proto = new DifferentialTrajectoryProto();

  /**
   * Constructs a DifferentialTrajectory.
   *
   * @param samples the samples of the trajectory. Order does not matter as they will be ordered
   *     internally.
   */
  @Json.Creator
  public DifferentialTrajectory(List<DifferentialSample> samples) {
    super(samples);

    instances++;
    UsageReporting.reportUsage("DifferentialTrajectory", String.valueOf(instances));
  }

  /**
   * Constructs a DifferentialTrajectory.
   *
   * @param samples the samples of the trajectory. Order does not matter as they will be ordered
   *     internally.
   */
  public DifferentialTrajectory(DifferentialSample[] samples) {
    super(samples);

    instances++;
    UsageReporting.reportUsage("DifferentialTrajectory", String.valueOf(instances));
  }

  /**
   * Constructs a DifferentialTrajectory.
   *
   * @param kinematics the kinematics of the drivetrain.
   * @param samples the samples of the trajectory. Order does not matter as they will be ordered
   *     internally.
   */
  public DifferentialTrajectory(
      DifferentialDriveKinematics kinematics, List<? extends HolonomicSample> samples) {
    this(samples.stream().map(s -> new DifferentialSample(s, kinematics)).toList());
  }

  /**
   * Interpolates between two samples using numerical integration of the differential drive
   * differential equation.
   *
   * @param start The starting sample.
   * @param end The ending sample.
   * @param t The interpolation parameter between 0 and 1.
   * @return The interpolated sample.
   */
  @Override
  public DifferentialSample interpolate(
      DifferentialSample start, DifferentialSample end, double t) {
    double interpTime = MathUtil.lerp(start.time, end.time, t);

    double interpDt = interpTime - start.time;

    // The integration state holds wheel velocities (vₗ, vᵣ), which are
    // frame-invariant; the field-relative chassis velocity is reconstructed from
    // the integrated wheel velocities and heading below.
    Matrix<N6, N1> initialState =
        VecBuilder.fill(
            start.pose.getX(),
            start.pose.getY(),
            start.pose.getRotation().getRadians(),
            start.leftVelocity,
            start.rightVelocity,
            start.velocity.omega);

    // Wheel and angular accelerations are computed by finite difference between
    // the two samples (frame-independent, so no kinematics/trackwidth is needed).
    double segmentDt = end.time - start.time;
    double leftAccel = segmentDt == 0 ? 0 : (end.leftVelocity - start.leftVelocity) / segmentDt;
    double rightAccel = segmentDt == 0 ? 0 : (end.rightVelocity - start.rightVelocity) / segmentDt;
    double angularAccel =
        segmentDt == 0 ? 0 : (end.velocity.omega - start.velocity.omega) / segmentDt;
    Vector<N3> initialInput = VecBuilder.fill(leftAccel, rightAccel, angularAccel);

    // integrate state derivatives [vₗ, vᵣ, ω, aₗ, aᵣ, α] to new states [x, y, θ, vₗ, vᵣ, ω]
    Matrix<N6, N1> endState =
        NumericalIntegration.tsit5(this::dynamics, initialState, initialInput, interpDt);

    double x = endState.get(0, 0);
    double y = endState.get(1, 0);
    double theta = endState.get(2, 0);

    double vl = endState.get(3, 0);
    double vr = endState.get(4, 0);
    double vx = (vl + vr) / 2.0;
    double omega = endState.get(5, 0);

    double ax = MathUtil.lerp(start.acceleration.ax, end.acceleration.ax, t);
    double ay = MathUtil.lerp(start.acceleration.ay, end.acceleration.ay, t);
    double alpha = MathUtil.lerp(start.acceleration.alpha, end.acceleration.alpha, t);

    // Reconstruct the field-relative velocity from robot-relative forward velocity.
    Rotation2d heading = Rotation2d.fromRadians(theta);
    ChassisVelocities fieldVelocity =
        new ChassisVelocities(vx, 0.0, omega).toFieldRelative(heading);

    return new DifferentialSample(
        interpTime,
        new Pose2d(x, y, heading),
        fieldVelocity,
        new ChassisAccelerations(ax, ay, alpha),
        vl,
        vr);
  }

  /**
   * Computes the differential drive dynamics: ẋ = Ax + Bu.
   *
   * @param state [x, y, θ, vₗ, vᵣ, ω]
   * @param input [aₗ, aᵣ, α]
   * @return the state derivatives [vₗ, vᵣ, ω, aₗ, aᵣ, α]
   */
  private Vector<N6> dynamics(Matrix<N6, N1> state, Matrix<N3, N1> input) {
    double theta = state.get(2, 0);
    double vl = state.get(3, 0);
    double vr = state.get(4, 0);
    double omega = state.get(5, 0);
    double leftAccel = input.get(0, 0);
    double rightAccel = input.get(1, 0);
    double alpha = input.get(2, 0);

    double v = (vl + vr) / 2.0;

    return VecBuilder.fill(
        v * Math.cos(theta), v * Math.sin(theta), omega, leftAccel, rightAccel, alpha);
  }

  /**
   * Transforms all poses in the trajectory by the given transform.
   *
   * @param transform The transform to apply to the trajectory.
   * @return The transformed trajectory.
   */
  public DifferentialTrajectory transformBy(Transform2d transform) {
    Pose2d firstPose = start().pose;
    Pose2d transformedFirstPose = firstPose.transformBy(transform);

    // The whole trajectory is rigidly rotated by the transform's rotation, so
    // the field-relative velocities and accelerations rotate by the same amount.
    Rotation2d rotation = transform.getRotation();

    DifferentialSample transformedFirstSample =
        new DifferentialSample(
            start().time,
            transformedFirstPose,
            start().velocity.toFieldRelative(rotation),
            start().acceleration.toFieldRelative(rotation),
            start().leftVelocity,
            start().rightVelocity);

    Stream<DifferentialSample> transformedSamples =
        samples.stream()
            .skip(1)
            .map(
                sample ->
                    new DifferentialSample(
                        sample.time,
                        transformedFirstPose.plus(sample.pose.minus(firstPose)),
                        sample.velocity.toFieldRelative(rotation),
                        sample.acceleration.toFieldRelative(rotation),
                        sample.leftVelocity,
                        sample.rightVelocity));

    return new DifferentialTrajectory(
        Stream.concat(Stream.of(transformedFirstSample), transformedSamples).toList());
  }

  /**
   * Concatenates this trajectory with another trajectory.
   *
   * @param other the other trajectory to concatenate with this one.
   * @return a new trajectory that is the concatenation of this trajectory and the other trajectory.
   */
  public DifferentialTrajectory concatenate(Trajectory<DifferentialSample> other) {
    if (other.samples.isEmpty()) {
      return this;
    }

    var timeShifted =
        other.samples.stream()
            .map(
                s ->
                    new DifferentialSample(
                        s.time + duration(),
                        s.pose,
                        s.velocity,
                        s.acceleration,
                        s.leftVelocity,
                        s.rightVelocity));

    return new DifferentialTrajectory(Stream.concat(samples.stream(), timeShifted).toList());
  }

  /**
   * Returns a new trajectory that is relative to the given pose.
   *
   * @param other the pose to which the trajectory should be relative.
   * @return a new trajectory relative to the given pose.
   */
  public DifferentialTrajectory relativeTo(Pose2d other) {
    return new DifferentialTrajectory(samples.stream().map(s -> s.relativeTo(other)).toList());
  }

  /**
   * Loads a trajectory from a JSON stream.
   *
   * @param stream the stream to read from
   * @return the deserialized trajectory
   * @throws IOException if there's an error reading the file or parsing the JSON
   */
  public static DifferentialTrajectory loadFromStream(InputStream stream) throws IOException {
    return Jsonb.instance().type(DifferentialTrajectory.class).fromJson(stream);
  }

  /**
   * Loads a trajectory from a JSON file.
   *
   * @param file the file to read from
   * @return the deserialized trajectory
   * @throws IOException if there's an error reading the file or parsing the JSON
   */
  public static DifferentialTrajectory loadFromFile(File file) throws IOException {
    return loadFromStream(Files.newInputStream(file.toPath()));
  }

  /**
   * Loads a trajectory from a JSON file.
   *
   * @param filename the path to the file to read from
   * @return the deserialized trajectory
   * @throws IOException if there's an error reading the file or parsing the JSON
   */
  public static DifferentialTrajectory loadFromFile(String filename) throws IOException {
    return loadFromFile(new File(filename));
  }
}
