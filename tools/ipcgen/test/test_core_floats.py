"""Little-endian IEEE-754 golden vectors and transactional native codecs."""
import math
import pytest
from .test_core_emitter import FIXTURES, run_cli
from .test_core_cross import load
from .core_build import build_generated, command


def test_portable_float_backends(tmp_path):
    for backend in ('core_cpp', 'core_c', 'core_python'):
        result = run_cli(FIXTURES / 'floats.idl', tmp_path, '--backend', backend,
                         '--service-id', '42', '--schema-version', '3')
        assert result.returncode == 0, result.stderr
    command([build_generated(tmp_path, 'floats')('floats-test')])
    api = load(tmp_path / 'floats_core.py')
    for small, large, golden in (
        (1.0, -2.5, '0000803f00000000000004c0'),
        (-0.0, -0.0, '000000800000000000000080'),
        (math.inf, -math.inf, '0000807f000000000000f0ff'),
        (2.0**-149, 2.0**-1074, '010000000100000000000000'),
    ):
        value = {'small': small, 'large': large}
        encoded = api.encode_sample(value)
        assert encoded.hex() == golden
        assert api.encode_sample(api.decode_sample(encoded)) == encoded
        assert api.decode_sample(encoded) == value
        with pytest.raises(api.CodecError):
            api.decode_sample(encoded[:-1])
    assert math.isnan(api.decode_sample(bytes.fromhex('3412c07f785634120000f87f'))['small'])
    for bad in (1, True, '1', 1e300):
        with pytest.raises(api.CodecError):
            api.encode_sample({'small': bad, 'large': 0.0})
    value = {'value': {'small': -0.0, 'large': math.inf}}
    assert api.decode_copy_request(api.encode_copy_request(value)) == value

    batch = {'fixed': [-0.0, 1.0], 'variable': [math.inf, -2.5]}
    assert api.encode_float_batch(batch).hex() == '000000800000803f0200000000000000f07f00000000000004c0'
    assert api.decode_float_batch(api.encode_float_batch(batch)) == batch
    for invalid in ({'fixed': [0.0], 'variable': []}, {'fixed': [0.0, 1.0], 'variable': [0.0]*3}):
        with pytest.raises(api.CodecError):
            api.encode_float_batch(invalid)
