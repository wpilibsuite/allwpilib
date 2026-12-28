// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.system;

import org.wpilib.math.linalg.MatBuilder;
import org.wpilib.math.numbers.N1;
import org.wpilib.math.numbers.N2;
import org.wpilib.math.util.Nat;

/** Linear system factories. */
public final class Models {
  private Models() {
    // Utility class
  }

  /**
   * Creates an angular velocity state-space model from physical constants.
   *
   * <p>This model applies to rotating mechanisms whose angular velocity is controlled, such as
   * flywheels, shooter wheels, and rollers.
   *
   * <p>The states are [angular velocity], the inputs are [voltage], and the outputs are [angular
   * velocity].
   *
   * @param motor The motor (or gearbox) attached to the mechanism.
   * @param J The moment of inertia J of the mechanism.
   * @param gearing Gear ratio from motor to mechanism (greater than 1 is a reduction).
   * @return Angular velocity state-space model.
   * @throws IllegalArgumentException if J &lt;= 0 or gearing &lt;= 0.
   */
  public static LinearSystem<N1, N1, N1> angularVelocityFromPhysicalConstants(
      DCMotor motor, double J, double gearing) {
    if (J <= 0.0) {
      throw new IllegalArgumentException("J must be greater than zero.");
    }
    if (gearing <= 0.0) {
      throw new IllegalArgumentException("gearing must be greater than zero.");
    }

    var A =
        MatBuilder.fill(
            Nat.N1(), Nat.N1(), -Math.pow(gearing, 2) * motor.Kt / (motor.Kv * motor.R * J));
    var B = MatBuilder.fill(Nat.N1(), Nat.N1(), gearing * motor.Kt / (motor.R * J));
    var C = MatBuilder.fill(Nat.N1(), Nat.N1(), 1.0);
    var D = MatBuilder.fill(Nat.N1(), Nat.N1(), 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates an angular velocity state-space model from SysId constants kᵥ (V/(rad/s)) and kₐ
   * (V/(rad/s²)) from the feedforward model u = kᵥv + kₐa.
   *
   * <p>This model applies to rotating mechanisms whose angular velocity is controlled, such as
   * flywheels, shooter wheels, and rollers.
   *
   * <p>The states are [angular velocity], the inputs are [voltage], and the outputs are [angular
   * velocity].
   *
   * @param kV The velocity gain, in V/(rad/s).
   * @param kA The acceleration gain, in V/(rad/s²).
   * @return Angular velocity state-space model.
   * @throws IllegalArgumentException if kV &lt; 0 or kA &lt;= 0.
   * @see <a
   *     href="https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid">https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid</a>
   */
  public static LinearSystem<N1, N1, N1> angularVelocityFromSysId(double kV, double kA) {
    if (kV < 0.0) {
      throw new IllegalArgumentException("Kv must be greater than or equal to zero.");
    }
    if (kA <= 0.0) {
      throw new IllegalArgumentException("Ka must be greater than zero.");
    }

    var A = MatBuilder.fill(Nat.N1(), Nat.N1(), -kV / kA);
    var B = MatBuilder.fill(Nat.N1(), Nat.N1(), 1.0 / kA);
    var C = MatBuilder.fill(Nat.N1(), Nat.N1(), 1.0);
    var D = MatBuilder.fill(Nat.N1(), Nat.N1(), 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates a linear position state-space model from physical constants.
   *
   * <p>This model applies to mechanisms whose linear position is controlled, such as elevators,
   * linear slides, and telescoping arms. Gravity is not modeled; compensate for it with a
   * feedforward (e.g., kG) if needed.
   *
   * <p>The states are [position, velocity], the inputs are [voltage], and the outputs are
   * [position, velocity].
   *
   * @param motor The motor (or gearbox) attached to the carriage.
   * @param mass The mass of the carriage, in kilograms.
   * @param radius The radius of the driving drum, pulley, or sprocket, in meters.
   * @param gearing Gear ratio from motor to carriage (greater than 1 is a reduction).
   * @return Linear position state-space model.
   * @throws IllegalArgumentException if mass &lt;= 0, radius &lt;= 0, or gearing &lt;= 0.
   */
  public static LinearSystem<N2, N1, N2> linearPositionFromPhysicalConstants(
      DCMotor motor, double mass, double radius, double gearing) {
    if (mass <= 0.0) {
      throw new IllegalArgumentException("mass must be greater than zero.");
    }
    if (radius <= 0.0) {
      throw new IllegalArgumentException("radius must be greater than zero.");
    }
    if (gearing <= 0.0) {
      throw new IllegalArgumentException("gearing must be greater than zero.");
    }

    var A =
        MatBuilder.fill(
            Nat.N2(),
            Nat.N2(),
            0.0,
            1.0,
            0.0,
            -Math.pow(gearing, 2) * motor.Kt / (motor.R * Math.pow(radius, 2) * mass * motor.Kv));
    var B =
        MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, gearing * motor.Kt / (motor.R * radius * mass));
    var C = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.0, 0.0, 1.0);
    var D = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates a linear position state-space model from SysId constants kᵥ (V/(m/s)) and kₐ (V/(m/s²))
   * from the feedforward model u = kᵥv + kₐa.
   *
   * <p>This model applies to mechanisms whose linear position is controlled, such as elevators,
   * linear slides, and telescoping arms. Gravity is not modeled; compensate for it with a
   * feedforward (e.g., kG) if needed.
   *
   * <p>The states are [position, velocity], the inputs are [voltage], and the outputs are
   * [position, velocity].
   *
   * @param kV The velocity gain, in V/(m/s).
   * @param kA The acceleration gain, in V/(m/s²).
   * @return Linear position state-space model.
   * @throws IllegalArgumentException if kV &lt; 0 or kA &lt;= 0.
   * @see <a
   *     href="https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid">https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid</a>
   */
  public static LinearSystem<N2, N1, N2> linearPositionFromSysId(double kV, double kA) {
    if (kV < 0.0) {
      throw new IllegalArgumentException("Kv must be greater than or equal to zero.");
    }
    if (kA <= 0.0) {
      throw new IllegalArgumentException("Ka must be greater than zero.");
    }

    var A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.0, 1.0, 0.0, -kV / kA);
    var B = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, 1.0 / kA);
    var C = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.0, 0.0, 1.0);
    var D = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates an angular position state-space model from physical constants.
   *
   * <p>This model applies to rotating mechanisms whose angle is controlled, such as single-jointed
   * arms, wrists, and turrets. Gravity is not modeled; compensate for it with a feedforward (e.g.,
   * kG cos(θ)) if needed.
   *
   * <p>The states are [angle, angular velocity], the inputs are [voltage], and the outputs are
   * [angle, angular velocity].
   *
   * @param motor The motor (or gearbox) attached to the mechanism.
   * @param J The moment of inertia J of the mechanism.
   * @param gearing Gear ratio from motor to mechanism (greater than 1 is a reduction).
   * @return Angular position state-space model.
   * @throws IllegalArgumentException if J &lt;= 0 or gearing &lt;= 0.
   */
  public static LinearSystem<N2, N1, N2> angularPositionFromPhysicalConstants(
      DCMotor motor, double J, double gearing) {
    if (J <= 0.0) {
      throw new IllegalArgumentException("J must be greater than zero.");
    }
    if (gearing <= 0.0) {
      throw new IllegalArgumentException("gearing must be greater than zero.");
    }

    var A =
        MatBuilder.fill(
            Nat.N2(),
            Nat.N2(),
            0.0,
            1.0,
            0.0,
            -Math.pow(gearing, 2) * motor.Kt / (motor.Kv * motor.R * J));
    var B = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, gearing * motor.Kt / (motor.R * J));
    var C = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.0, 0.0, 1.0);
    var D = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates an angular position state-space model from SysId constants kᵥ (V/(rad/s)) and kₐ
   * (V/(rad/s²)) from the feedforward model u = kᵥv + kₐa.
   *
   * <p>This model applies to rotating mechanisms whose angle is controlled, such as single-jointed
   * arms, wrists, and turrets. Gravity is not modeled; compensate for it with a feedforward (e.g.,
   * kG cos(θ)) if needed.
   *
   * <p>The states are [angle, angular velocity], the inputs are [voltage], and the outputs are
   * [angle, angular velocity].
   *
   * @param kV The velocity gain, in V/(rad/s).
   * @param kA The acceleration gain, in V/(rad/s²).
   * @return Angular position state-space model.
   * @throws IllegalArgumentException if kV &lt; 0 or kA &lt;= 0.
   * @see <a
   *     href="https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid">https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid</a>
   */
  public static LinearSystem<N2, N1, N2> angularPositionFromSysId(double kV, double kA) {
    if (kV < 0.0) {
      throw new IllegalArgumentException("Kv must be greater than or equal to zero.");
    }
    if (kA <= 0.0) {
      throw new IllegalArgumentException("Ka must be greater than zero.");
    }

    var A = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.0, 1.0, 0.0, -kV / kA);
    var B = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, 1.0 / kA);
    var C = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.0, 0.0, 1.0);
    var D = MatBuilder.fill(Nat.N2(), Nat.N1(), 0.0, 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates a differential drive state-space model from physical constants.
   *
   * <p>The states are [left velocity, right velocity], the inputs are [left voltage, right
   * voltage], and the outputs are [left velocity, right velocity].
   *
   * @param motor The motor (or gearbox) driving the drivetrain.
   * @param mass The mass of the robot in kilograms.
   * @param r The radius of the wheels in meters.
   * @param rb The radius of the base (half of the trackwidth), in meters.
   * @param J The moment of inertia of the robot.
   * @param gearing Gear ratio from motor to wheel (greater than 1 is a reduction).
   * @return Differential drive state-space model.
   * @throws IllegalArgumentException if mass &lt;= 0, r &lt;= 0, rb &lt;= 0, J &lt;= 0, or gearing
   *     &lt;= 0.
   */
  public static LinearSystem<N2, N2, N2> differentialDriveFromPhysicalConstants(
      DCMotor motor, double mass, double r, double rb, double J, double gearing) {
    if (mass <= 0.0) {
      throw new IllegalArgumentException("mass must be greater than zero.");
    }
    if (r <= 0.0) {
      throw new IllegalArgumentException("r must be greater than zero.");
    }
    if (rb <= 0.0) {
      throw new IllegalArgumentException("rb must be greater than zero.");
    }
    if (J <= 0.0) {
      throw new IllegalArgumentException("J must be greater than zero.");
    }
    if (gearing <= 0.0) {
      throw new IllegalArgumentException("gearing must be greater than zero.");
    }

    double C1 = -Math.pow(gearing, 2) * motor.Kt / (motor.Kv * motor.R * Math.pow(r, 2));
    double C2 = gearing * motor.Kt / (motor.R * r);

    var A =
        MatBuilder.fill(
            Nat.N2(),
            Nat.N2(),
            (1 / mass + Math.pow(rb, 2) / J) * C1,
            (1 / mass - Math.pow(rb, 2) / J) * C1,
            (1 / mass - Math.pow(rb, 2) / J) * C1,
            (1 / mass + Math.pow(rb, 2) / J) * C1);
    var B =
        MatBuilder.fill(
            Nat.N2(),
            Nat.N2(),
            (1 / mass + Math.pow(rb, 2) / J) * C2,
            (1 / mass - Math.pow(rb, 2) / J) * C2,
            (1 / mass - Math.pow(rb, 2) / J) * C2,
            (1 / mass + Math.pow(rb, 2) / J) * C2);
    var C = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.0, 0.0, 1.0);
    var D = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.0, 0.0, 0.0, 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates a differential drive state-space model from SysId constants kᵥ and kₐ in both linear
   * {(V/(m/s), (V/(m/s²))} and angular {(V/(m/s), (V/(m/s²))} cases, where the angular gains are
   * expressed in terms of wheel velocity.
   *
   * <p>The states are [left velocity, right velocity], the inputs are [left voltage, right
   * voltage], and the outputs are [left velocity, right velocity].
   *
   * @param kvLinear The linear velocity gain in volts per (meters per second).
   * @param kaLinear The linear acceleration gain in volts per (meters per second squared).
   * @param kvAngular The angular velocity gain in volts per (meters per second).
   * @param kaAngular The angular acceleration gain in volts per (meters per second squared).
   * @return Differential drive state-space model.
   * @throws IllegalArgumentException if kvLinear &lt;= 0, kaLinear &lt;= 0, kvAngular &lt;= 0, or
   *     kaAngular &lt;= 0.
   * @see <a
   *     href="https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid">https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid</a>
   */
  public static LinearSystem<N2, N2, N2> differentialDriveFromSysId(
      double kvLinear, double kaLinear, double kvAngular, double kaAngular) {
    if (kvLinear <= 0.0) {
      throw new IllegalArgumentException("Kv,linear must be greater than zero.");
    }
    if (kaLinear <= 0.0) {
      throw new IllegalArgumentException("Ka,linear must be greater than zero.");
    }
    if (kvAngular <= 0.0) {
      throw new IllegalArgumentException("Kv,angular must be greater than zero.");
    }
    if (kaAngular <= 0.0) {
      throw new IllegalArgumentException("Ka,angular must be greater than zero.");
    }

    double A1 = -0.5 * (kvLinear / kaLinear + kvAngular / kaAngular);
    double A2 = -0.5 * (kvLinear / kaLinear - kvAngular / kaAngular);
    double B1 = 0.5 / kaLinear + 0.5 / kaAngular;
    double B2 = 0.5 / kaLinear - 0.5 / kaAngular;

    var A = MatBuilder.fill(Nat.N2(), Nat.N2(), A1, A2, A2, A1);
    var B = MatBuilder.fill(Nat.N2(), Nat.N2(), B1, B2, B2, B1);
    var C = MatBuilder.fill(Nat.N2(), Nat.N2(), 1.0, 0.0, 0.0, 1.0);
    var D = MatBuilder.fill(Nat.N2(), Nat.N2(), 0.0, 0.0, 0.0, 0.0);

    return new LinearSystem<>(A, B, C, D);
  }

  /**
   * Creates a differential drive state-space model from SysId constants kᵥ and kₐ in both linear
   * {(V/(m/s), (V/(m/s²))} and angular {(V/(rad/s), (V/(rad/s²))} cases.
   *
   * <p>The states are [left velocity, right velocity], the inputs are [left voltage, right
   * voltage], and the outputs are [left velocity, right velocity].
   *
   * @param kvLinear The linear velocity gain in volts per (meters per second).
   * @param kaLinear The linear acceleration gain in volts per (meters per second squared).
   * @param kvAngular The angular velocity gain in volts per (radians per second).
   * @param kaAngular The angular acceleration gain in volts per (radians per second squared).
   * @param trackwidth The distance between the differential drive's left and right wheels, in
   *     meters.
   * @return Differential drive state-space model.
   * @throws IllegalArgumentException if kvLinear &lt;= 0, kaLinear &lt;= 0, kvAngular &lt;= 0,
   *     kaAngular &lt;= 0, or trackwidth &lt;= 0.
   * @see <a
   *     href="https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid">https://github.com/wpilibsuite/allwpilib/tree/main/tools/sysid</a>
   */
  public static LinearSystem<N2, N2, N2> differentialDriveFromSysId(
      double kvLinear, double kaLinear, double kvAngular, double kaAngular, double trackwidth) {
    if (kvLinear <= 0.0) {
      throw new IllegalArgumentException("Kv,linear must be greater than zero.");
    }
    if (kaLinear <= 0.0) {
      throw new IllegalArgumentException("Ka,linear must be greater than zero.");
    }
    if (kvAngular <= 0.0) {
      throw new IllegalArgumentException("Kv,angular must be greater than zero.");
    }
    if (kaAngular <= 0.0) {
      throw new IllegalArgumentException("Ka,angular must be greater than zero.");
    }
    if (trackwidth <= 0.0) {
      throw new IllegalArgumentException("r must be greater than zero.");
    }

    // We want to find a factor to include in Kv,angular that will convert
    // `u = Kv,angular omega` to `u = Kv,angular v`.
    //
    // v = omega r
    // omega = v/r
    // omega = 1/r v
    // omega = 1/(trackwidth/2) v
    // omega = 2/trackwidth v
    //
    // So multiplying by 2/trackwidth converts the angular gains from V/(rad/s)
    // to V/(m/s).
    return differentialDriveFromSysId(
        kvLinear, kaLinear, kvAngular * 2.0 / trackwidth, kaAngular * 2.0 / trackwidth);
  }
}
