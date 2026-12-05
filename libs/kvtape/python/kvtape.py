"""kvtape: named append-only key-value tapes. See kvtape.md."""
import re

_FIXTURE = "kvtape_fixture.txt"
_STATE = "kvtape_state.txt"
_NAME = re.compile(r"[a-z0-9_]{1,16}")
_KEY = re.compile(r"[a-z0-9_.:-]{1,32}")
_LIMIT = 1 << 53


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


def _parse(text):
    tapes, cur = {}, None
    for line in text.splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "tape":
            cur = tapes.setdefault(f[1], [])
        elif f[0] == "put":
            cur.append((f[1], int(f[2])))
        elif f[0] == "del":
            cur.append((f[1], None))
    return tapes


def _live(log):
    live = {}
    for k, v in log:
        if v is None:
            live.pop(k, None)
        else:
            live[k] = v
    return live


class Client:
    def __init__(self, fixture, save):
        self._tapes = _parse(fixture)
        self._save_to = save
        self._calls = 0

    def _dump(self):
        out = []
        for name in sorted(self._tapes):
            out.append(f"tape {name}")
            for k, v in self._tapes[name]:
                out.append(f"del {k}" if v is None else f"put {k} {v}")
        return "".join(line + "\n" for line in out)

    def _call(self):
        self._calls += 1

    def _done(self):
        if self._save_to:
            with open(self._save_to, "w") as f:
                f.write(self._dump() + f"calls {self._calls}\n")

    def _tape(self, tape):
        if not isinstance(tape, str) or not _NAME.fullmatch(tape):
            raise Invalid(f"bad tape name {tape!r}")
        if tape not in self._tapes:
            raise NotFound(f"no tape {tape}")
        return self._tapes[tape]

    @staticmethod
    def _key(key):
        if not isinstance(key, str) or not _KEY.fullmatch(key):
            raise Invalid(f"bad key {key!r}")

    def _run(self, fn):
        self._call()
        try:
            return fn()
        finally:
            self._done()

    def @@create(self, «tape»):
        def go():
            if not isinstance(tape, str) or not _NAME.fullmatch(tape):
                raise Invalid(f"bad tape name {tape!r}")
            if tape in self._tapes:
                raise Conflict(f"tape {tape} exists")
            self._tapes[tape] = []
        return self._run(go)

    def @@open(self, «tape»):
        def go():
            self._tape(tape)
        return self._run(go)

    def @@put(self, «tape, key, value»):
        def go():
            self._key(key)
            log = self._tape(tape)
            if not isinstance(value, int) or not -_LIMIT < value < _LIMIT:
                raise Invalid(f"bad value {value!r}")
            log.append((key, value))
            return len(log) - 1
        return self._run(go)

    def @@get(self, «tape, key»):
        def go():
            self._key(key)
            live = _live(self._tape(tape))
            if key not in live:
                raise NotFound(f"no key {key}")
            return live[key]
        return self._run(go)

    def @@remove(self, «tape, key»):
        def go():
            self._key(key)
            log = self._tape(tape)
            if key not in _live(log):
                raise NotFound(f"no key {key}")
            log.append((key, None))
            return len(log) - 1
        return self._run(go)

    def @@contains(self, «tape, key»):
        def go():
            self._key(key)
            return key in _live(self._tape(tape))
        return self._run(go)

    def @@size(self, «tape»):
        return self._run(lambda: len(_live(self._tape(tape))))

    def @@records(self, «tape»):
        return self._run(lambda: len(self._tape(tape)))

    def @@scan(self, «tape, prefix, after, limit»):
        def go():
            log = self._tape(tape)
            if not isinstance(limit, int) or not 1 <= limit <= 100:
                raise Invalid(f"bad limit {limit!r}")
            live = _live(log)
            keys = sorted(k for k in live if k.startswith(prefix) and k.encode() > after.encode())
            return [(k, live[k]) for k in keys[:limit]]
        return self._run(go)

    def @@compact(self, «tape»):
        def go():
            log = self._tape(tape)
            live, last = _live(log), {}
            for i, (k, v) in enumerate(log):
                if v is not None:
                    last[k] = i
            keep = sorted((last[k], k) for k in live)
            dropped = len(log) - len(keep)
            log[:] = [(k, live[k]) for _, k in keep]
            return dropped
        return self._run(go)

    def @@mark(self, «tape»):
        return self._run(lambda: len(self._tape(tape)))

    def @@rewind(self, «tape, offset»):
        def go():
            log = self._tape(tape)
            if not isinstance(offset, int) or not 0 <= offset <= len(log):
                raise Invalid(f"bad offset {offset!r}")
            del log[offset:]
        return self._run(go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
