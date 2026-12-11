"""Aether 2.0 bounded C++20, C99 and hosted Python IDL generator."""

from .types import TYPE_MAP
from .lexer import (
    tokenize, Token,
    TOK_KEYWORD, TOK_IDENT, TOK_NUMBER, TOK_SYMBOL, TOK_ATTR, TOK_EOF,
)
from .parser import (
    Parser, IdlFile, Method, Notification, Param,
    EnumValue, EnumDef, StructField, StructDef,
)
from .core_parser import CoreParser
from .core_schema import validate_core_schema, emit_core_manifest
from .core_emitter import emit_core_header
from .core_c_emitter import emit_core_c
from .core_python_emitter import emit_core_python

__all__ = [
    "TYPE_MAP",
    "tokenize", "Token",
    "TOK_KEYWORD", "TOK_IDENT", "TOK_NUMBER", "TOK_SYMBOL", "TOK_ATTR", "TOK_EOF",
    "Parser", "IdlFile", "Method", "Notification", "Param",
    "EnumValue", "EnumDef", "StructField", "StructDef",
    "CoreParser", "validate_core_schema", "emit_core_manifest",
    "emit_core_header", "emit_core_c", "emit_core_python",
]
