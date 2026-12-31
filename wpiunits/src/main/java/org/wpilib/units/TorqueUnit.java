// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.units;

import org.wpilib.units.measure.Torque;

/** A unit of torque like {@link org.wpilib.units.Units#NewtonMeters}. */
public final class TorqueUnit extends MultUnit<DistanceUnit, ForceUnit> {
  private static final CombinatoryUnitCache<DistanceUnit, ForceUnit, TorqueUnit> cache =
      new CombinatoryUnitCache<>(TorqueUnit::new);

  private static final CombinatoryUnitCache<AngularMomentumUnit, TimeUnit, TorqueUnit> mtCache =
      new CombinatoryUnitCache<>(TorqueUnit::new);

  TorqueUnit(DistanceUnit distanceUnit, ForceUnit forceUnit) {
    super(
        distanceUnit.isBaseUnit() && forceUnit.isBaseUnit()
            ? null
            : combine(distanceUnit.getBaseUnit(), forceUnit.getBaseUnit()),
        distanceUnit,
        forceUnit);
  }

  TorqueUnit(
      MultUnit<DistanceUnit, ForceUnit> baseUnit,
      UnaryFunction toBaseConverter,
      UnaryFunction fromBaseConverter,
      String name,
      String symbol) {
    super(baseUnit, toBaseConverter, fromBaseConverter, name, symbol);
  }

  TorqueUnit(AngularMomentumUnit angularMomentum, TimeUnit time) {
    super(
        angularMomentum.isBaseUnit() && time.isBaseUnit()
            ? Units.NewtonMeters // base unit of torque
            : combine(angularMomentum, time),
        new DistanceUnit(
            BaseUnits.DistanceUnit, angularMomentum.toBaseUnits(1) / time.toBaseUnits(1), "", ""),
        Units.Newtons,
        angularMomentum.name() + " per " + time.name(),
        angularMomentum.symbol() + "/" + time.symbol());
  }

  /**
   * Combines a unit of distance and force to create a unit of torque.
   *
   * @param distance the distance unit
   * @param force the force unit
   * @return the combined torque unit
   */
  public static TorqueUnit combine(DistanceUnit distance, ForceUnit force) {
    return cache.combine(distance, force);
  }

  /**
   * Combines angular momentum and time into torque.
   *
   * @param angularMomentum the unit of angular momentum
   * @param time the unit of time
   * @return the combined unit of torque
   */
  public static TorqueUnit combine(AngularMomentumUnit angularMomentum, TimeUnit time) {
    return mtCache.combine(angularMomentum, time);
  }

  /**
   * Combines angular momentum and time into torque.
   *
   * @param time the unit of time
   * @param angularMomentum the unit of angular momentum
   * @return the combined unit of torque
   */
  public static TorqueUnit combine(TimeUnit time, AngularMomentumUnit angularMomentum) {
    return combine(angularMomentum, time);
  }

  @Override
  public TorqueUnit getBaseUnit() {
    return (TorqueUnit) super.getBaseUnit();
  }

  @Override
  public Torque of(double magnitude) {
    return new Torque(magnitude, toBaseUnits(magnitude), this);
  }

  @Override
  public Torque ofBaseUnits(double baseUnitMagnitude) {
    return new Torque(fromBaseUnits(baseUnitMagnitude), baseUnitMagnitude, this);
  }

  @Override
  public Torque zero() {
    return (Torque) super.zero();
  }

  @Override
  public Torque one() {
    return (Torque) super.one();
  }

  @Override
  public VelocityUnit<TorqueUnit> per(TimeUnit time) {
    return VelocityUnit.combine(this, time);
  }

  /**
   * Creates a ratio unit between this unit and an arbitrary other unit.
   *
   * @param other the other unit
   * @param <U> the type of the other unit
   * @return the ratio unit
   */
  public <U extends Unit> PerUnit<TorqueUnit, U> per(U other) {
    return PerUnit.combine(this, other);
  }

  /**
   * Converts a measurement value in terms of another unit to this unit.
   *
   * @param magnitude the magnitude of the measurement in terms of the other unit
   * @param otherUnit the other unit
   * @return the value of the measurement in terms of this unit
   */
  public double convertFrom(double magnitude, TorqueUnit otherUnit) {
    return fromBaseUnits(otherUnit.toBaseUnits(magnitude));
  }
}
