import math

import pytest
import robotpy_apriltag
from wpimath import Pose3d, Rotation3d, Transform3d, Translation3d

TAG_SIZE = 0.1651
FX = FY = 600
CX = 320
CY = 240
CONFIG = robotpy_apriltag.AprilTagPoseEstimator.Config(TAG_SIZE, FX, FY, CX, CY)

# Transform from the camera to the tag poses' coordinate frame
CAMERA_TO_ORIGIN = Transform3d(
    Translation3d(0.1, -0.05, 3), Rotation3d(0.1, -0.2, 0.05)
)


def project_corners(tag_pose):
    h = TAG_SIZE / 2
    offsets = [
        Translation3d(0, -h, -h),
        Translation3d(0, h, -h),
        Translation3d(0, h, h),
        Translation3d(0, -h, h),
    ]
    corners = []
    for offset in offsets:
        p = tag_pose.translation() + offset.rotate_by(tag_pose.rotation())
        c = p.rotate_by(CAMERA_TO_ORIGIN.rotation()) + CAMERA_TO_ORIGIN.translation()
        corners.append(FX * c.x / c.z + CX)
        corners.append(FY * c.y / c.z + CY)
    return corners


def assert_transform_close(actual, expected):
    for a, e in [
        (actual.translation(), expected.translation()),
        (actual.rotation(), expected.rotation()),
    ]:
        assert a.x == pytest.approx(e.x, abs=1e-5)
        assert a.y == pytest.approx(e.y, abs=1e-5)
        assert a.z == pytest.approx(e.z, abs=1e-5)


def test_multi_tag():
    tag_poses = {
        1: Pose3d(0, 0, 0, Rotation3d(0, math.radians(90), 0)),
        2: Pose3d(0.5, 0.2, 0.1, Rotation3d(0, math.radians(80), math.radians(10))),
    }
    ids = [1, 2, 7]
    corners = [project_corners(tag_poses[1]), project_corners(tag_poses[2]), [0] * 8]

    estimator = robotpy_apriltag.AprilTagClusterPoseEstimator(CONFIG)
    estimate = estimator.estimate(ids, corners, tag_poses)

    assert_transform_close(estimate.pose1, CAMERA_TO_ORIGIN)
    assert estimate.error1 < 1e-3


def test_single_tag():
    tag_poses = {4: Pose3d(0.2, 0.1, 0, Rotation3d(0, math.radians(90), 0))}

    estimator = robotpy_apriltag.AprilTagClusterPoseEstimator(CONFIG)
    estimate = estimator.estimate([4], [project_corners(tag_poses[4])], tag_poses)

    assert_transform_close(estimate.pose1, CAMERA_TO_ORIGIN)
    assert estimate.error1 <= estimate.error2


def test_no_known_tags():
    estimator = robotpy_apriltag.AprilTagClusterPoseEstimator(CONFIG)
    estimate = estimator.estimate([1], [[0] * 8], {})

    assert math.isinf(estimate.error1)
    assert math.isinf(estimate.error2)


def test_mismatched_lengths():
    estimator = robotpy_apriltag.AprilTagClusterPoseEstimator(CONFIG)
    with pytest.raises(ValueError):
        estimator.estimate([1, 2], [[0] * 8], {})


def test_none_detection():
    estimator = robotpy_apriltag.AprilTagClusterPoseEstimator(CONFIG)
    with pytest.raises(ValueError):
        estimator.estimate([None], {})


def test_is_pose_estimator():
    estimator = robotpy_apriltag.AprilTagClusterPoseEstimator(CONFIG)
    assert isinstance(estimator, robotpy_apriltag.AprilTagPoseEstimator)
    assert estimator.get_config() == CONFIG
