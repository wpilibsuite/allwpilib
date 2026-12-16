import pytest
import wpilib_drivers
from wpilib_drivers import limelight


def test_limelight_api():
    Limelight = limelight.Limelight
    assert Limelight.STALE_FRAME_SECONDS == pytest.approx(0.25)
    assert Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES == 4096
    assert Limelight.MAX_SHARED_MAP_BYTES == 262144
    assert Limelight.SYSTEMCORE_USB_0 == "limelightsc0"

    camera = Limelight("limelight-test")
    assert camera.get_name() == "limelight-test"
    assert camera.get_status() == limelight.Status.NO_DATA
    results = camera.get_latest_results()
    assert results.status == limelight.Status.NO_DATA
    assert not results.has_target()
    assert not camera.is_connected()
    assert results.tx == 0.0
    assert (
        camera.read_accepted_pose_estimates(limelight.PoseEstimateType.MT2_WPIBLUE)
        == []
    )

    config = limelight.PoseEstimateConfig.default_mt2().with_min_tag_count(2)
    camera.with_pose_estimate_config_mt2(config)
    camera.with_telemetry_path("vision/test")
    camera.log_telemetry()

    with pytest.raises(ValueError):
        limelight.FieldMap.from_string("")
    with pytest.raises(RuntimeError):
        limelight.FieldMap.from_deploy_directory("missing")
    with pytest.raises(ValueError):
        limelight.PipelineConfiguration.from_string("")
    with pytest.raises(RuntimeError):
        limelight.PipelineConfiguration.from_deploy_directory("missing")
