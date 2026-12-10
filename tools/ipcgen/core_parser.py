"""Portable-only syntax extensions, preserving the legacy IDL parser unchanged."""

import re
from dataclasses import dataclass, field
from typing import Optional

from .lexer import TOK_ATTR, TOK_EOF, TOK_IDENT, TOK_KEYWORD, TOK_SYMBOL
from .parser import IdlFile, Param, Parser, StructDef, StructField
from .types import TYPE_MAP


@dataclass
class CoreField(StructField):
    max_count: Optional[int] = None


@dataclass
class CoreParam(Param):
    max_count: Optional[int] = None


@dataclass
class Topic:
    name: str
    topic_id: int
    params: list
    line: int = 0


@dataclass
class CoreIdlFile(IdlFile):
    topics: list = field(default_factory=list)


class CoreParser(Parser):
    """Reuse legacy blocks and tokens, adding bounded sequences and topic blocks."""

    def parse(self):
        idl = CoreIdlFile(service_name="")
        seen_topics = False
        while self.peek().kind != TOK_EOF:
            token = self.peek()
            if token.kind == TOK_KEYWORD and token.value == "enum":
                idl.enums.append(self._parse_enum())
            elif token.kind == TOK_KEYWORD and token.value == "struct":
                idl.structs.append(self._parse_struct())
            elif token.kind == TOK_KEYWORD and token.value == "service":
                self._parse_service(idl)
            elif token.kind == TOK_KEYWORD and token.value == "notifications":
                self._parse_notifications(idl)
            elif token.kind == TOK_IDENT and token.value == "topics":
                if seen_topics:
                    raise SyntaxError(f"Line {token.line}: duplicate topics block")
                self._parse_topics(idl)
                seen_topics = True
            else:
                raise SyntaxError(f"Line {token.line}: unexpected portable schema block {token.value!r}")
        if not self._seen_service:
            raise SyntaxError("No service block found")
        return idl

    def _type_and_bound(self):
        token = self.advance()
        if token.value not in TYPE_MAP and token.value not in self._user_types:
            raise SyntaxError(f"Line {token.line}: unknown type {token.value!r}")
        array_size = None
        max_count = None
        if self.peek().kind == TOK_ATTR:
            attribute = self.advance()
            value = attribute.value.strip()
            if value.isdigit():
                array_size = int(value)
            else:
                match = re.fullmatch(r"max\s*=\s*(\d+)", value)
                if not match:
                    raise SyntaxError(f"Line {attribute.line}: expected fixed [N] or bounded [max=N]")
                max_count = int(match.group(1))
            if (array_size if array_size is not None else max_count) < 1:
                raise SyntaxError(f"Line {attribute.line}: array bound must be >= 1")
        if token.value == "string" and array_size is None and max_count is None:
            raise SyntaxError(f"Line {token.line}: 'string' requires a size")
        return token.value, array_size, max_count

    def _parse_struct(self):
        self.expect(TOK_KEYWORD, "struct")
        name = self.expect(TOK_IDENT)
        if name.value in self._user_types or name.value in TYPE_MAP:
            raise SyntaxError(f"Line {name.line}: type {name.value!r} already defined")
        self.expect(TOK_SYMBOL, "{")
        fields = []
        seen = set()
        while self.peek().value != "}":
            type_name, array_size, max_count = self._type_and_bound()
            member = self.expect(TOK_IDENT)
            if member.value in seen:
                raise SyntaxError(f"Line {member.line}: duplicate field name {member.value!r}")
            self.expect(TOK_SYMBOL, ";")
            fields.append(CoreField(type_name, member.value, array_size, max_count))
            seen.add(member.value)
        self.expect(TOK_SYMBOL, "}")
        self.expect(TOK_SYMBOL, ";")
        if not fields:
            raise SyntaxError(f"Line {name.line}: struct {name.value!r} has no fields")
        self._user_types.add(name.value)
        return StructDef(name.value, fields)

    def _parse_param(self):
        attribute = self.expect(TOK_ATTR)
        direction = attribute.value.strip()
        if direction not in ("in", "out"):
            raise SyntaxError(f"Line {attribute.line}: expected [in] or [out]")
        type_name, array_size, max_count = self._type_and_bound()
        name = self.expect(TOK_IDENT)
        return CoreParam(direction, type_name, name.value, direction == "out",
                         array_size, name.line, max_count)

    def _parse_topics(self, idl):
        self.expect(TOK_IDENT, "topics")
        name = self.expect(TOK_IDENT)
        if idl.service_name and idl.service_name != name.value:
            raise SyntaxError(f"Line {name.line}: topics service name mismatch")
        idl.service_name = name.value
        self.expect(TOK_SYMBOL, "{")
        names = set()
        identities = set()
        while self.peek().value != "}":
            attribute = self.expect(TOK_ATTR)
            match = re.fullmatch(r"topic\s*=\s*(\d+)", attribute.value)
            if not match:
                raise SyntaxError(f"Line {attribute.line}: expected [topic=N]")
            identity = int(match.group(1))
            self.expect(TOK_KEYWORD, "void")
            topic_name = self.expect(TOK_IDENT)
            params = self._parse_params()
            self.expect(TOK_SYMBOL, ";")
            if topic_name.value in names or identity in identities:
                raise SyntaxError(f"Line {topic_name.line}: duplicate topic name or ID")
            if any(p.direction != "in" for p in params):
                raise SyntaxError(f"Line {topic_name.line}: topic fields must be [in]")
            names.add(topic_name.value)
            identities.add(identity)
            idl.topics.append(Topic(topic_name.value, identity, params, topic_name.line))
        self.expect(TOK_SYMBOL, "}")
        self.expect(TOK_SYMBOL, ";")
