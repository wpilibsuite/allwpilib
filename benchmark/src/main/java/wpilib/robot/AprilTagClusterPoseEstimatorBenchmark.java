// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package wpilib.robot;

import java.util.LinkedHashMap;
import java.util.Map;
import java.util.concurrent.TimeUnit;
import org.openjdk.jmh.annotations.Benchmark;
import org.openjdk.jmh.annotations.BenchmarkMode;
import org.openjdk.jmh.annotations.Level;
import org.openjdk.jmh.annotations.Mode;
import org.openjdk.jmh.annotations.OutputTimeUnit;
import org.openjdk.jmh.annotations.Param;
import org.openjdk.jmh.annotations.Scope;
import org.openjdk.jmh.annotations.Setup;
import org.openjdk.jmh.annotations.State;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.math.geometry.Translation3d;
import org.wpilib.vision.apriltag.AprilTagClusterPoseEstimator;
import org.wpilib.vision.apriltag.AprilTagPoseEstimate;
import org.wpilib.vision.apriltag.AprilTagPoseEstimator;

/**
 * Benchmarks {@link AprilTagClusterPoseEstimator#estimate(int[], double[][], Map)}, which copies
 * the detections and the whole tag pose map through JNI on every call.
 *
 * <p>The inputs match BM_AprilTagClusterPoseEstimate in AprilTagClusterPoseEstimatorBenchmark.hpp,
 * so the difference between the two is what the Java side and JNI cost.
 */
@BenchmarkMode(Mode.AverageTime)
@OutputTimeUnit(TimeUnit.MICROSECONDS)
public class AprilTagClusterPoseEstimatorBenchmark {
  // Same camera as AprilTagClusterPoseEstimatorTest
  private static final AprilTagPoseEstimator.Config CONFIG =
      new AprilTagPoseEstimator.Config(0.1651, 600, 600, 320, 240);
  private static final Transform3d CAMERA_TO_ORIGIN =
      new Transform3d(new Translation3d(0.1, -0.05, 3), new Rotation3d(0.1, -0.2, 0.05));

  // Number of tags on a 2026 FRC field
  private static final int FIELD_TAGS = 32;

  // Visible tag positions on a wall 3 m in front of the camera, innermost first
  private static final double[][] VISIBLE_TAG_POSITIONS = {
    {-0.15, -0.15},
    {0.15, -0.15},
    {-0.15, 0.15},
    {0.15, 0.15},
    {-0.45, -0.15},
    {0.45, -0.15},
    {-0.45, 0.15},
    {0.45, 0.15}
  };

  // Rotation that turns a tag to face the camera
  private static final Rotation3d FACING_CAMERA = new Rotation3d(0, Math.PI / 2, 0);

  /** Detections and tag poses for one camera frame. */
  @State(Scope.Benchmark)
  public static class EstimateState {
    /** Number of tags the camera sees, all with known poses. */
    @Param({"1", "2", "4", "8"})
    public int visibleTags;

    /** Whether the tag pose map holds a whole field's tags instead of only the visible ones. */
    @Param({"false", "true"})
    public boolean wholeField;

    AprilTagClusterPoseEstimator estimator;
    int[] ids;
    double[][] corners;
    Map<Integer, Pose3d> tagPoses;

    /** Builds the detections and tag poses. */
    @Setup(Level.Trial)
    public void setup() {
      estimator = new AprilTagClusterPoseEstimator(CONFIG);
      ids = new int[visibleTags];
      corners = new double[visibleTags][];
      tagPoses = new LinkedHashMap<>();
      for (int i = 0; i < visibleTags; i++) {
        double[] position = VISIBLE_TAG_POSITIONS[i];
        var pose = new Pose3d(position[0], position[1], 0, FACING_CAMERA);
        ids[i] = i + 1;
        corners[i] = projectCorners(pose, i);
        tagPoses.put(ids[i], pose);
      }
      if (wholeField) {
        // The rest of the field's tags, out of view
        for (int id = visibleTags + 1; id <= FIELD_TAGS; id++) {
          tagPoses.put(id, new Pose3d(0.5 * id, 6, 1, new Rotation3d(0, 0, 0.1 * id)));
        }
      }
    }
  }

  /**
   * AprilTagClusterPoseEstimator.estimate() benchmark.
   *
   * @param state benchmark state
   * @return pose estimate
   */
  @Benchmark
  public AprilTagPoseEstimate estimate(EstimateState state) {
    return state.estimator.estimate(state.ids, state.corners, state.tagPoses);
  }

  // Projects a tag's corners into the camera the way AprilTagClusterPoseEstimatorTest does, then
  // moves them by up to a quarter pixel so the solve doesn't see exact corners. The C++ benchmark
  // uses the same values.
  private static double[] projectCorners(Pose3d tagPose, int tag) {
    double h = CONFIG.tagSize / 2;
    Translation3d[] offsets = {
      new Translation3d(0, -h, -h),
      new Translation3d(0, h, -h),
      new Translation3d(0, h, h),
      new Translation3d(0, -h, h)
    };
    double[] corners = new double[8];
    for (int i = 0; i < 4; i++) {
      var p = tagPose.getTranslation().plus(offsets[i].rotateBy(tagPose.getRotation()));
      var c = p.rotateBy(CAMERA_TO_ORIGIN.getRotation()).plus(CAMERA_TO_ORIGIN.getTranslation());
      int k = 8 * tag + 2 * i;
      corners[2 * i] = CONFIG.fx * c.getX() / c.getZ() + CONFIG.cx + noise(k);
      corners[2 * i + 1] = CONFIG.fy * c.getY() / c.getZ() + CONFIG.cy + noise(k + 1);
    }
    return corners;
  }

  private static double noise(int k) {
    return 0.25 * Math.sin(1.7 * k + 0.3);
  }
}
