"""Strict bounded UTF-8, cross-language bytes and transactional malformed input."""
import pytest
from .test_core_emitter import FIXTURES, run_cli
from .test_core_cross import load
from .core_build import build_generated, command
from .conftest import parse
from ipcgen.core_schema import validate_core_schema


def test_portable_text_backends(tmp_path):
    for backend in ('core_cpp', 'core_c', 'core_python'):
        result = run_cli(FIXTURES / 'text.idl', tmp_path, '--backend', backend,
                         '--service-id', '42', '--schema-version', '3')
        assert result.returncode == 0, result.stderr
    command([build_generated(tmp_path, 'text')('text-test')])
    api = load(tmp_path / 'labels_core.py')
    for value, golden in (
        ('', '0000'), ('a\0bcdefg', '08006100626364656667'),
        ('\U00010000\U0010ffff', '0800f0908080f48fbfbf'),
        ('\u0080\u0800\ud7ff', '0800c280e0a080ed9fbf'),
    ):
        assert api.encode_text({'label': value}).hex() == golden
        assert api.decode_text(bytes.fromhex(golden)) == {'label': value}
    for raw in ('010080', '0200c080', '0300e08080', '0300eda080', '0400f4908080',
                '0400f0808080', '0100f5', '0200e282', '0200c241', '0900', '0101', '020061', '000061'):
        with pytest.raises(api.CodecError):
            api.decode_text(bytes.fromhex(raw))
    for value in (b'a', '\ud800', 'a'*9, '\U00010000'*3):
        with pytest.raises(api.CodecError):
            api.encode_text({'label': value})
    nested = {'items': [{'label': ''}, {'label': 'µ'}]}
    assert api.decode_nested_text(api.encode_nested_text(nested)) == nested
    value = {'value': {'label': 'abc'}}
    assert api.decode_echo_request(api.encode_echo_request(value)) == value


def test_text_capacity_budget():
    schema = validate_core_schema(parse('struct T {string[62] value;}; service S {};'), 1, 1)
    assert schema.sizes['T'] == 64 and schema.minimum_sizes['T'] == 2
    for source in ('struct T {string[63] value;}; service S {};',
                   'service S {[method=1] int M([in] string[41] value);};',
                   'service S {[method=1] int M([out] string[37] value);};'):
        with pytest.raises(ValueError):
            validate_core_schema(parse(source), 1, 1)
