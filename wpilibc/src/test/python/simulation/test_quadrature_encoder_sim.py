from wpilib import QuadratureEncoder
from wpilib.simulation import QuadratureEncoderSim


def test_quadrature_encoder_channels(wpilib_state):
    QuadratureEncoderSim.create_for_index(0).reset_data()
    encoder = QuadratureEncoder(0, 1, False, QuadratureEncoder.EncodingType.X4)
    sim = QuadratureEncoderSim(encoder)
    sim.set_count(42)

    assert encoder.get() == 42
    assert QuadratureEncoderSim.create_for_channel(0).get_count() == 42
    assert QuadratureEncoderSim.create_for_channel(1).get_count() == 42
    assert encoder.get_telemetry_type() == "QuadratureEncoder"
