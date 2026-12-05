from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LANGS_DIR = ROOT / "langs"

# Shell commands run with the workspace as the working directory. {lr} is the
# directory holding the language's support files: /opt/lr in its container,
# langs/<name> on the host.

# glibc has no C11 Annex K (_s) functions, so the check that demands them
# cannot be satisfied by any program on this toolchain.
# Lint looks for likely bugs, never style: the analyzer, and the bugprone
# checks that flag wrong behaviour rather than a risky habit.
_C_TIDY = ("clang-tidy --quiet --warnings-as-errors='*' "
           "--checks='-*,clang-analyzer-*,"
           "-clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling,"
           "bugprone-use-after-move,bugprone-dangling-handle,bugprone-sizeof-expression,"
           "bugprone-suspicious-memset-usage,bugprone-suspicious-string-compare,"
           "bugprone-undefined-memory-manipulation,bugprone-infinite-loop,"
           "bugprone-misplaced-operator-in-strlen-in-alloc,bugprone-not-null-terminated-result,"
           "bugprone-string-literal-with-embedded-nul,bugprone-unused-return-value,"
           "bugprone-integer-division,bugprone-signed-char-misuse,bugprone-macro-parentheses' ")


@dataclass(frozen=True)
class Lang:
    name: str
    display: str
    source: str
    toolchain: str
    build: str
    run: str
    lint: str
    grade_build: str | None = None
    # A command that succeeds only when every tool above is present and real.
    probe: str = "true"
    # True when build only checks syntax and run needs nothing it produces.
    build_is_check: bool = False
    manifest: dict = field(default_factory=dict)
    env: dict = field(default_factory=dict)

    @property
    def image(self) -> str:
        return f"lr-{self.name}"

    def dockerfile_dir(self) -> Path:
        return LANGS_DIR / self.name


LANGS = {
    l.name: l
    for l in [
        Lang(
            name="rust",
            probe='cargo --version && cargo clippy --version',
            display="Rust",
            source="src/main.rs",
            toolchain="Rust 2024 edition, stable rustc and cargo, offline: the standard library only, no crates. "
                      "Your program is src/main.rs in the provided Cargo package; it is built with cargo build --release.",
            build="cargo build --release --offline --quiet",
            run="./target/release/main",
            lint="cargo clippy --release --offline --quiet -- -A warnings -D clippy::correctness -D clippy::suspicious -D unused_must_use -D unconditional_recursion -D overflowing_literals",
            manifest={"Cargo.toml": '[package]\nname = "main"\nversion = "0.1.0"\nedition = "2024"\n\n[dependencies]\n'},
        ),
        Lang(
            name="go",
            probe='go version && command -v gofmt',
            display="Go",
            source="main.go",
            toolchain="Go 1.24, the standard library only, no network. Your program is main.go in "
                      "the provided module lr, package main; it is built with go build.",
            build="go build -o main .",
            run="./main",
            lint="go vet .",
            manifest={"go.mod": "module lr\n\ngo 1.24\n"},
            env={"GOFLAGS": "-mod=mod", "GOPROXY": "off", "GOTOOLCHAIN": "local"},
        ),
        Lang(
            name="javascript",
            probe="node --version && eslint --version | grep -q '^v[0-9]'",
            build_is_check=True,
            display="JavaScript",
            source="main.js",
            toolchain="ECMAScript 2024 on Node.js 22, CommonJS. No standard library: the only permitted host calls "
                      "are require('fs').readFileSync(0) to read stdin and process.stdout.write (or console.log) to "
                      "write stdout, plus require('./name') for a library provided in the workspace. "
                      "Your program is main.js, run with node main.js.",
            build="node --check main.js",
            run="node --permission --allow-fs-read=\"$PWD/*\" --allow-fs-write=\"$PWD/*\" main.js",
            lint="eslint --no-warn-ignored -c {lr}/eslint.config.mjs main.js",
        ),
        Lang(
            name="lua",
            probe='lua5.4 -v && luac5.4 -v && luacheck --version',
            build_is_check=True,
            display="Lua",
            source="main.lua",
            toolchain="Lua 5.4 (PUC-Rio, not LuaJIT), the standard libraries of the 5.4 reference manual, "
                      "no LuaRocks. Your program is main.lua, run with lua main.lua.",
            build="luac5.4 -p main.lua",
            run="lua5.4 main.lua",
            lint="luacheck main.lua --no-config --std lua54 --no-color --codes --only 1 511 512",
        ),
        Lang(
            name="c",
            probe='gcc --version && clang-tidy --version',
            display="C",
            source="main.c",
            toolchain="C17 with gcc, libc only (link with -lm is provided). Your program is main.c, built with any library .c files in the workspace by "
                      "gcc -std=c17 -O2 -Wall -Wextra. Hidden tests run on an AddressSanitizer and "
                      "UndefinedBehaviorSanitizer build: a memory error fails the test.",
            build="gcc -std=c17 -O2 -Wall -Wextra -o main *.c -lm",
            grade_build="gcc -std=c17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o main *.c -lm",
            run="./main",
            lint="gcc -std=c17 -Wall -Wno-unused -Werror -fsyntax-only main.c && " + _C_TIDY + "main.c -- -std=c17",
        ),
        Lang(
            name="cpp",
            probe='g++ --version && clang-tidy --version',
            display="C++",
            source="main.cpp",
            toolchain="C++20 with g++, the standard library only. Your program is main.cpp, built with "
                      "g++ -std=c++20 -O2 -Wall -Wextra. Hidden tests run on an AddressSanitizer and "
                      "UndefinedBehaviorSanitizer build: a memory error fails the test.",
            build="g++ -std=c++20 -O2 -Wall -Wextra -o main main.cpp",
            grade_build="g++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -o main main.cpp",
            run="./main",
            lint="g++ -std=c++20 -Wall -Wno-unused -Werror -fsyntax-only main.cpp && " + _C_TIDY + "main.cpp -- -std=c++20",
        ),
        Lang(
            name="python",
            probe='python3 --version && ruff --version',
            build_is_check=True,
            display="Python",
            source="main.py",
            toolchain="Python 3.13 (CPython), the standard library only. Your program is main.py, run with python main.py.",
            build="python3 -m py_compile main.py",
            run="python3 main.py",
            lint="ruff check --no-cache --config {lr}/ruff.toml --output-format concise main.py",
        ),
    ]
}

# Leaks are not memory errors in a process that exits, and LeakSanitizer needs
# ptrace, which some container hosts deny.
SANITIZER_ENV = {"ASAN_OPTIONS": "detect_leaks=0:abort_on_error=0", "UBSAN_OPTIONS": "print_stacktrace=1"}


def get(name: str) -> Lang:
    try:
        return LANGS[name]
    except KeyError:
        raise SystemExit(f"unknown language {name!r}; choose from {', '.join(LANGS)}") from None
