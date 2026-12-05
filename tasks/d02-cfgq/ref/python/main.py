import re
import sys
from dataclasses import dataclass, field

NAME = r"[a-z][a-z0-9_]*"
NAME_RE = re.compile(NAME + r"\Z")
HEADER_RE = re.compile(r"\[[ \t]*(" + NAME + r")[ \t]*(?::([ \t]*" + NAME + r"[ \t]*(?:,[ \t]*" + NAME
                       + r"[ \t]*)*))?\]\Z")
INT_RE = re.compile(r"-?[0-9]+\Z")
INT_MIN, INT_MAX = -(1 << 63), (1 << 63) - 1
ESCAPES = {'"': '"', "\\": "\\", "$": "$", "t": "\t"}
WS = " \t"


class ParseError(Exception):
    pass


class QueryError(Exception):
    pass


@dataclass(frozen=True)
class Ref:
    """A ${...} reference; section is None when it names a key of the same section."""
    section: str | None
    key: str


@dataclass
class Value:
    kind: str
    scalar: object = None
    parts: list = field(default_factory=list)
    items: list = field(default_factory=list)


@dataclass
class Section:
    name: str
    parents: list = field(default_factory=list)
    entries: dict = field(default_factory=dict)


def parse_parts(text, escapes):
    """Splits string text into literal pieces and Refs. With escapes, a backslash
    escapes the next character, and an escaped $ never starts a reference."""
    parts, buf, i = [], [], 0
    while i < len(text):
        c = text[i]
        if escapes and c == "\\":
            if i + 1 >= len(text) or text[i + 1] not in ESCAPES:
                raise ParseError("bad escape")
            buf.append(ESCAPES[text[i + 1]])
            i += 2
        elif c == "$" and text.startswith("${", i):
            end = text.find("}", i)
            if end < 0:
                raise ParseError("bad reference")
            inner = text[i + 2:end]
            sec, dot, key = inner.partition(".")
            if dot and NAME_RE.match(sec) and NAME_RE.match(key):
                ref = Ref(sec, key)
            elif not dot and NAME_RE.match(inner):
                ref = Ref(None, inner)
            else:
                raise ParseError("bad reference")
            parts.append("".join(buf))
            parts.append(ref)
            buf = []
            i = end + 1
        else:
            buf.append(c)
            i += 1
    parts.append("".join(buf))
    return [p for p in parts if p != ""]


def scan_quoted(text, start):
    """Returns the raw body of the quoted string at text[start] and the index after it."""
    i = start + 1
    while i < len(text):
        if text[i] == "\\":
            i += 2
            continue
        if text[i] == '"':
            return text[start + 1:i], i + 1
        i += 1
    raise ParseError("unterminated string")


def parse_scalar(text):
    if text in ("true", "false"):
        return Value("bool", scalar=text == "true")
    if INT_RE.match(text):
        n = int(text)
        if not INT_MIN <= n <= INT_MAX:
            raise ParseError("integer out of range")
        return Value("int", scalar=n)
    return None


def parse_list(text):
    items, i = [], 1
    while True:
        while i < len(text) and text[i] in WS:
            i += 1
        if i < len(text) and text[i] == "]" and not items:
            i += 1
            break
        if i < len(text) and text[i] == '"':
            body, i = scan_quoted(text, i)
            items.append(Value("string", parts=parse_parts(body, True)))
        else:
            j = i
            while j < len(text) and text[j] not in ",]":
                j += 1
            item = parse_scalar(text[i:j].strip(WS))
            if item is None:
                raise ParseError("bad list")
            items.append(item)
            i = j
        while i < len(text) and text[i] in WS:
            i += 1
        if i < len(text) and text[i] == ",":
            i += 1
            continue
        if i < len(text) and text[i] == "]":
            i += 1
            break
        raise ParseError("bad list")
    if text[i:].strip(WS):
        raise ParseError("bad list")
    return Value("list", items=items)


def parse_value(text):
    if text == "":
        raise ParseError("missing value")
    scalar = parse_scalar(text)
    if scalar is not None:
        return scalar
    if text[0] == '"':
        body, end = scan_quoted(text, 0)
        if text[end:].strip(WS):
            raise ParseError("trailing text")
        return Value("string", parts=parse_parts(body, True))
    if text[0] == "[":
        return parse_list(text)
    return Value("string", parts=parse_parts(text, False))


class Config:
    def __init__(self):
        self.sections = {}

    def header(self, line):
        m = HEADER_RE.match(line)
        if not m:
            raise ParseError("bad section header")
        name = m.group(1)
        parents = [p.strip(WS) for p in m.group(2).split(",")] if m.group(2) else []
        if parents and name in self.sections:
            raise ParseError("parents redeclared")
        for i, parent in enumerate(parents):
            if parent in parents[:i]:
                raise ParseError(f"duplicate parent {parent}")
            if parent not in self.sections:
                raise ParseError(f"unknown parent {parent}")
        if name not in self.sections:
            self.sections[name] = Section(name, [self.sections[p] for p in parents])
        return self.sections[name]

    @staticmethod
    def store(section, key, value):
        section.entries[key] = value

    def entry(self, section, line):
        key, eq, rest = line.partition("=")
        if not eq:
            raise ParseError("missing =")
        key = key.strip(WS)
        if not NAME_RE.match(key):
            raise ParseError("bad key")
        if section is None:
            raise ParseError("key outside section")
        value = parse_value(rest.strip(WS))
        if key in section.entries:
            raise ParseError(f"duplicate key {key}")
        self.store(section, key, value)

    def parse(self, lines):
        current = None
        for number, raw in enumerate(lines, 1):
            line = raw.strip(WS)
            try:
                if not line or line[0] in "#;":
                    continue
                if line[0] == "[":
                    current = self.header(line)
                else:
                    self.entry(current, line)
            except ParseError as err:
                raise ParseError(f"line {number}: {err}") from None

    def section(self, name):
        if name not in self.sections:
            raise QueryError(f"no section {name}")
        return self.sections[name]

    @staticmethod
    def lineage(section):
        """The section, then each parent's lineage in turn, each section once."""
        order, seen = [], set()

        def visit(s):
            if s.name in seen:
                return
            seen.add(s.name)
            order.append(s)
            for p in s.parents:
                visit(p)

        visit(section)
        return order

    def find(self, section, key):
        """The section of section's lineage that defines key, or None."""
        return next((s for s in self.lineage(section) if key in s.entries), None)

    def lookup(self, section, key):
        """The value of key as seen from section, or None."""
        owner = self.find(section, key)
        return owner.entries[key] if owner else None

    def keys(self, section):
        return sorted({k for s in self.lineage(section) for k in s.entries})

    def value(self, sec_name, key):
        section = self.section(sec_name)
        value = self.lookup(section, key)
        if value is None:
            raise QueryError(f"no key {sec_name}.{key}")
        return section, value


class Evaluator:
    """Expands references; the active list holds the (section, key) pairs
    being expanded, so that a reference back into one of them is a cycle.
    A reference without a section resolves in the section the value is seen
    from, which for an inherited value is not the one that defines it."""

    def __init__(self, config):
        self.config = config
        self.active = []

    def resolve(self, ref, context):
        sec_name = ref.section or context.name
        section = self.config.sections.get(sec_name)
        value = self.config.lookup(section, ref.key) if section else None
        if value is None:
            raise QueryError(f"undefined reference {sec_name}.{ref.key}")
        if (sec_name, ref.key) in self.active:
            raise QueryError(f"reference cycle at {sec_name}.{ref.key}")
        self.active.append((sec_name, ref.key))
        try:
            return self.display(value, section, quote=False)
        finally:
            self.active.pop()

    def text(self, value, context):
        out = []
        for part in value.parts:
            out.append(part if isinstance(part, str) else self.resolve(part, context))
        return "".join(out)

    def display(self, value, context, quote):
        if value.kind == "int":
            return str(value.scalar)
        if value.kind == "bool":
            return "true" if value.scalar else "false"
        if value.kind == "string":
            s = self.text(value, context)
            return f'"{s}"' if quote else s
        return "[" + ", ".join(self.display(v, context, True) for v in value.items) + "]"

    def top(self, sec_name, key, value):
        self.active = [(sec_name, key)]
        return self.display(value, self.config.sections[sec_name], quote=False)


def split_path(arg):
    sec, dot, key = arg.partition(".")
    if not dot or not NAME_RE.match(sec) or not NAME_RE.match(key):
        raise QueryError("bad query")
    return sec, key


def checked_sum(numbers):
    total = 0
    for n in numbers:
        total += n
        if not INT_MIN <= total <= INT_MAX:
            raise QueryError("overflow")
    return total


class Queries:
    def __init__(self, config):
        self.config = config
        self.ev = Evaluator(config)

    def q_sections(self):
        return [" ".join(self.config.sections) or "(none)"]

    def q_keys(self, sec_name):
        return [" ".join(self.config.keys(self.config.section(sec_name))) or "(none)"]

    def q_get(self, path):
        sec, key = split_path(path)
        _, value = self.config.value(sec, key)
        return [self.ev.top(sec, key, value)]

    def q_type(self, path):
        sec, key = split_path(path)
        _, value = self.config.value(sec, key)
        return [value.kind]

    def q_has(self, path):
        sec, key = split_path(path)
        section = self.config.section(sec)
        return ["true" if self.config.lookup(section, key) is not None else "false"]

    def q_len(self, path):
        sec, key = split_path(path)
        _, value = self.config.value(sec, key)
        if value.kind == "list":
            return [str(len(value.items))]
        if value.kind == "string":
            return [str(len(self.ev.top(sec, key, value)))]
        raise QueryError("no length")

    def q_sum(self, path):
        sec, key = split_path(path)
        _, value = self.config.value(sec, key)
        if value.kind == "int":
            return [str(value.scalar)]
        if value.kind == "list" and all(v.kind == "int" for v in value.items):
            return [str(checked_sum(v.scalar for v in value.items))]
        raise QueryError("not numeric")

    def q_dump(self, sec_name):
        section = self.config.section(sec_name)
        out = [f"[{sec_name}]"]
        for key in self.config.keys(section):
            value = self.config.lookup(section, key)
            try:
                out.append(f"{key} = {self.ev.top(sec_name, key, value)}")
            except QueryError as err:
                out.append(f"{key} ! {err}")
        return out

    def q_origin(self, path):
        sec, key = split_path(path)
        self.config.value(sec, key)
        return [self.config.find(self.config.section(sec), key).name]

    def q_lineage(self, sec_name):
        return [" ".join(s.name for s in self.config.lineage(self.config.section(sec_name)))]

    def q_set(self, path, text):
        sec, key = split_path(path)
        section = self.config.section(sec)
        try:
            value = parse_value(text.strip(WS))
        except ParseError as err:
            raise QueryError(str(err)) from None
        self.config.store(section, key, value)
        return ["ok"]

    def q_unset(self, path):
        sec, key = split_path(path)
        section = self.config.section(sec)
        if key not in section.entries:
            raise QueryError(f"no key {sec}.{key}")
        del section.entries[key]
        return ["ok"]

    def run(self, line):
        words = line.split()
        if words[0] == "set":
            words = line.strip(WS).split(None, 2)
            if len(words) < 3:
                raise QueryError("bad query")
            return self.q_set(words[1], words[2])
        commands = {
            "sections": (self.q_sections, 0),
            "keys": (self.q_keys, 1),
            "get": (self.q_get, 1),
            "type": (self.q_type, 1),
            "has": (self.q_has, 1),
            "len": (self.q_len, 1),
            "sum": (self.q_sum, 1),
            "dump": (self.q_dump, 1),
            "unset": (self.q_unset, 1),
            "origin": (self.q_origin, 1),
            "lineage": (self.q_lineage, 1),
        }
        handler, arity = commands.get(words[0], (None, -1))
        if handler is None or len(words) != arity + 1:
            raise QueryError("bad query")
        return handler(*words[1:])


def main():
    lines = sys.stdin.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    split = next((i for i, l in enumerate(lines) if l.strip(WS) == "%%"), len(lines))
    config = Config()
    try:
        config.parse(lines[:split])
    except ParseError as err:
        print(f"error: {err}")
        return
    queries = Queries(config)
    out = []
    for line in lines[split + 1:]:
        if not line.strip():
            continue
        try:
            out.extend(queries.run(line))
        except QueryError as err:
            out.append(f"error: {err}")
    sys.stdout.write("".join(s + "\n" for s in out))


if __name__ == "__main__":
    main()
