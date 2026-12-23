// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <benchmark/benchmark.h>

#include "CartPoleBenchmark.hpp"
#include "CholeskyRankUpdateBenchmark.hpp"
#include "DAREBenchmark.hpp"
#include "Geometry3dBenchmark.hpp"
#include "MatrixExpBenchmark.hpp"
#include "TravelingSalesmanBenchmark.hpp"

// CMake builds this project without apriltag when WPILIB_WITH_WPILIB is off.
#if __has_include("wpi/apriltag/AprilTagClusterPoseEstimator.hpp")
#include "AprilTagClusterPoseEstimatorBenchmark.hpp"

BENCHMARK(BM_AprilTagClusterPoseEstimate)
    ->ArgNames({"visibleTags", "wholeField"})
    ->ArgsProduct({{1, 2, 4, 8}, {0, 1}})
    ->Unit(benchmark::kMicrosecond);
#endif

BENCHMARK(BM_CartPole);
BENCHMARK(BM_CholeskyRankDowndate);
BENCHMARK(BM_CholeskyRankUpdate);
BENCHMARK(BM_DARE);
BENCHMARK(BM_Geometry3d_Twist3d_Exp);
BENCHMARK(BM_Geometry3d_Transform3d_Log);
BENCHMARK(BM_MatrixExp);
BENCHMARK(BM_TravelingSalesman_Transform);
BENCHMARK(BM_TravelingSalesman_Twist);

BENCHMARK_MAIN();
