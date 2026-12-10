"""Validated fixed-size schema model for the allocation-free core_cpp backend."""

import json
import re
from dataclasses import dataclass

from .parser import IdlFile, Method


SCALAR_WIDTHS = {
    "uint8": 1, "int8": 1, "uint16": 2, "int16": 2,
    "uint32": 4, "int32": 4, "uint64": 8, "int64": 8, "bool": 1,
}
CPP_KEYWORDS = set("""
alignas alignof and and_eq asm atomic_cancel atomic_commit atomic_noexcept auto
bitand bitor bool break case catch char char8_t char16_t char32_t class compl
concept const consteval constexpr constinit const_cast continue co_await co_return
co_yield decltype default delete do double dynamic_cast else enum explicit export
extern false float for friend goto if inline int long mutable namespace new noexcept
not not_eq nullptr operator or or_eq private protected public reflexpr register
reinterpret_cast requires return short signed sizeof static static_assert static_cast
struct switch synchronized template this thread_local throw true try typedef typeid
typename union unsigned using virtual void volatile wchar_t while xor xor_eq final override
""".split())


def snake_case(name: str) -> str:
    name = re.sub(r"([A-Z]+)([A-Z][a-z])", r"\1_\2", name)
    return re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", name).lower()


def checked_name(name: str) -> str:
    converted = snake_case(name)
    if (not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", name)
            or "__" in name or converted in CPP_KEYWORDS):
        raise ValueError(f"core_cpp: unsupported or reserved identifier {name!r}")
    return converted


def checked_integer(value: int, minimum: int, maximum: int, label: str) -> int:
    if type(value) is not int or not minimum <= value <= maximum:
        raise ValueError(f"core_cpp: {label} must be in [{minimum}, {maximum}]")
    return value


@dataclass(frozen=True)
class MethodLayout:
    method: Method
    name: str
    request_size: int
    response_size: int


@dataclass(frozen=True)
class CoreSchema:
    idl: IdlFile
    service_name: str
    service_id: int
    version: int
    names: dict
    sizes: dict
    methods: tuple


def validate_core_schema(idl: IdlFile, service_id: int, version: int) -> CoreSchema:
    """Reject unsupported schemas before emitting files or allocating C++ storage."""
    service_name = checked_name(idl.service_name)
    checked_integer(service_id, 1, 0xffffffff, "service ID")
    checked_integer(version, 1, 0xffff, "schema version")
    if idl.notifications:
        raise ValueError("core_cpp: notifications are not supported; use a legacy backend until kind routing is defined")

    names = {}
    sizes = dict(SCALAR_WIDTHS)
    depths = {name: 0 for name in SCALAR_WIDTHS}
    exported = {
        "client", "server", "detail", "codec_status", "codec_result", "completion_result",
        "response_result", "request_info", "k_service_id", "k_schema_version", "k_schema_prefix_size",
    }

    def reserve(name):
        if name in exported:
            raise ValueError(f"core_cpp: generated identifier collision for {name!r}")
        exported.add(name)

    def reserve_type(name):
        reserve(name)
        reserve(f"encode_{name}")
        reserve(f"decode_{name}")
        reserve(f"k_{name}_encoded_size")

    def fields_size(fields, containing_name):
        total = 0
        maximum_depth = 0
        field_names = set()
        for item in fields:
            field_name = checked_name(item.name)
            if field_name in field_names or field_name == containing_name:
                raise ValueError(f"core_cpp: field identifier collision for {item.name!r}")
            field_names.add(field_name)
            if item.type_name not in sizes:
                raise ValueError(f"core_cpp: unsupported field type {item.type_name!r}; strings and floats are not supported")
            count = 1 if item.array_size is None else checked_integer(item.array_size, 1, 64, "array bound")
            total += sizes[item.type_name] * count
            maximum_depth = max(maximum_depth, depths[item.type_name])
            if total > 64:
                raise ValueError("core_cpp: encoded value exceeds the 64-byte fixed-value limit")
        return total, maximum_depth

    for enum in idl.enums:
        name = checked_name(enum.name)
        if enum.name in sizes:
            raise ValueError(f"core_cpp: duplicate type {enum.name!r}")
        reserve_type(name)
        if not enum.values:
            raise ValueError(f"core_cpp: enum {enum.name!r} has no values")
        values = set()
        for value in enum.values:
            normalized = checked_name(value.name)
            if normalized in values or normalized == name:
                raise ValueError(f"core_cpp: enum identifier collision for {value.name!r}")
            values.add(normalized)
            checked_integer(value.value, 0, 0xffffffff, "enum value")
        names[enum.name] = name
        sizes[enum.name] = 4
        depths[enum.name] = 0

    for struct in idl.structs:
        name = checked_name(struct.name)
        if struct.name in sizes:
            raise ValueError(f"core_cpp: duplicate type {struct.name!r}")
        reserve_type(name)
        if not struct.fields:
            raise ValueError(f"core_cpp: struct {struct.name!r} has no fields")
        size, depth = fields_size(struct.fields, name)
        if depth >= 16:
            raise ValueError("core_cpp: structure nesting exceeds 16 levels")
        names[struct.name] = name
        sizes[struct.name] = size
        depths[struct.name] = depth + 1

    methods = []
    method_names = set()
    method_ids = set()
    for method in idl.methods:
        name = checked_name(method.name)
        checked_integer(method.method_id, 1, 0xffffffff, "method ID")
        if name in method_names or method.method_id in method_ids:
            raise ValueError(f"core_cpp: duplicate method name or ID for {method.name!r}")
        method_names.add(name)
        method_ids.add(method.method_id)
        for suffix in ("request", "response"):
            reserve_type(f"{name}_{suffix}")
        reserve(f"{name}_ticket")
        reserve(f"{name}_submission")
        seen_params = set()
        for param in method.params:
            normalized = checked_name(param.name)
            if normalized in seen_params:
                raise ValueError(f"core_cpp: parameter identifier collision for {param.name!r}")
            seen_params.add(normalized)
            if param.direction not in ("in", "out"):
                raise ValueError("core_cpp: invalid parameter direction")
        request_size, _ = fields_size([p for p in method.params if p.direction == "in"], f"{name}_request")
        response_size, _ = fields_size([p for p in method.params if p.direction == "out"], f"{name}_response")
        request_size += 6
        response_size += 6
        if request_size > 48 or response_size > 44:
            raise ValueError(
                f"core_cpp: method {method.name!r} encoded request/response sizes "
                f"{request_size}/{response_size} exceed RPC capacities 48/44 (including 6-byte schema prefix)")
        methods.append(MethodLayout(method, name, request_size, response_size))
    return CoreSchema(idl, service_name, service_id, version, names, sizes, tuple(methods))


def emit_core_manifest(schema: CoreSchema) -> str:
    """Deterministic identity/layout inventory; no paths, timestamps or host ABI sizes."""
    def fields(items):
        return [{"name": p.name, "type": p.type_name, "array_size": p.array_size} for p in items]
    document = {
        "encoding": "aether-core-cpp-v1",
        "service": schema.idl.service_name,
        "service_id": schema.service_id,
        "schema_version": schema.version,
        "enums": [{"name": e.name, "values": [{"name": v.name, "value": v.value} for v in e.values]}
                  for e in schema.idl.enums],
        "structs": [{"name": s.name, "encoded_size": schema.sizes[s.name], "fields": fields(s.fields)}
                    for s in schema.idl.structs],
        "methods": [{"name": m.method.name, "id": m.method.method_id,
                     "request_size": m.request_size, "response_size": m.response_size,
                     "request": fields([p for p in m.method.params if p.direction == "in"]),
                     "response": fields([p for p in m.method.params if p.direction == "out"])}
                    for m in schema.methods],
    }
    return json.dumps(document, indent=2, sort_keys=True) + "\n"
