import pytest
from wpilib_drivers import limelight
from wpilib_drivers.limelight import sim
from wpimath.geometry import Pose2d, Pose3d, Rotation2d, Rotation3d

FIELD_MAP = (
    '{"fiducials":['
    '{"family":"apriltag3_36h11_classic","id":1,"size":165.1,'
    '"transform":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],"unique":true}],'
    '"type":"frc","fieldlength":16.0,"fieldwidth":8.0}'
)


def test_limelight_sim_api():
    camera = limelight.Limelight("limelight-sim-py")
    custom = sim.LimelightHardware(1280, 800, 80.0, 90.0)
    assert custom.get_width_pixels() == 1280
    assert custom.get_height_pixels() == 800

    ll_sim = sim.LimelightSim(camera, sim.LimelightHardware.LIMELIGHT_4)
    ll_sim.with_seed(1).with_pixel_noise(0.0).with_capture_latency(
        5.0, 5.0
    ).with_targeting_latency(15.0, 15.0)
    ll_sim.with_field_map(limelight.FieldMap.from_string(FIELD_MAP))
    ll_sim.with_camera_pose(Pose3d(0.0, 0.0, 0.5, Rotation3d()))

    ll_sim.update(Pose2d(8.0, 4.0, Rotation2d()))
    assert ll_sim.get_visible_tag_ids() == [1]

    ll_sim.set_connected(False)
    ll_sim.set_connected(True)
    ll_sim.with_telemetry_path("sim_py/test")
    ll_sim.log_telemetry()

    centered_cam = limelight.Limelight("limelight-sim-py-centered")
    centered_sim = (
        sim.LimelightSim(centered_cam, sim.LimelightHardware.LIMELIGHT_4)
        .with_origin(sim.LimelightSim.Origin.CENTERED)
        .with_pixel_noise(0.0)
        .with_field_map(limelight.FieldMap.from_string(FIELD_MAP))
        .with_camera_pose(Pose3d(0.0, 0.0, 0.5, Rotation3d()))
    )
    centered_sim.update(Pose2d(0.0, 0.0, Rotation2d()))
    assert centered_sim.get_visible_tag_ids() == [1]

    with pytest.raises(ValueError):
        ll_sim.with_telemetry_path("")
