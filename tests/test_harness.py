import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from lr import langs
from lr.grade import grade_workspace
from lr.sandbox import BACKENDS
from lr.prompt import MAX_TOOL_CALLS, TOOLS, system_prompt
from lr.providers import AnthropicConversation, Conversation, Provider, ReferenceProvider, ToolCall, Turn
from lr.tasks import load_all
from lr.trial import run_trial
from lr.workspace import prepare

from .backend import BACKEND, needs, usable

PY = langs.get("python")
HELLO = load_all()[0]


def usage(out=10):
    return {"input": 5, "cache_write": 0, "cache_read": 0, "output": out}


class Scripted(Provider):
    name = "test"

    def __init__(self, turns):
        super().__init__("scripted")
        self.turns = turns

    def count_tokens(self, text):
        return len(text.encode())

    def conversation(self, system, user, ctx):
        p = self

        class C(Conversation):
            n = 0

            def next(self, max_output, timeout):
                t = p.turns[min(self.n, len(p.turns) - 1)]
                self.n += 1
                return t

            def reply(self, results):
                p.last_results = results
        return C()


def call(name, **inp):
    return Turn("", [ToolCall(f"id_{name}", name, inp)], "tool_use", usage(), 0.01)


WRITE_OK = call("write_file", path="main.py", content='print("Hello, World!")\n')
SUBMIT = call("submit")


@needs("python")
class HarnessTests(unittest.TestCase):
    def trial(self, turns):
        return run_trial(Scripted(turns), HELLO, PY, BACKEND, ref_tokens=23, calibration=1.0)

    def test_reference_agent_passes_every_metric_filled(self):
        row = run_trial(ReferenceProvider(), HELLO, PY, BACKEND, ref_tokens=23, calibration=1.0)
        self.assertEqual((row["pass"], row["ended"], row["tool_calls"]), (1, "submit", 4))
        self.assertEqual((row["first_build_ok"], row["calls_to_green"], row["lint_clean"]), (1, 3, 1))
        for k in ("resistance", "bloat", "tool_time", "cost_usd"):
            self.assertIsNotNone(row[k], k)

    def test_submit_grades_the_workspace(self):
        row = self.trial([WRITE_OK, SUBMIT])
        self.assertEqual((row["pass"], row["ended"], row["tool_calls"]), (1, "submit", 2))
        self.assertEqual((row["first_build_ok"], row["first_build_by"]), (1, "harness"))

    def test_stopping_without_submit_is_graded(self):
        row = self.trial([WRITE_OK, Turn("done", [], "end_turn", usage(), 0.01)])
        self.assertEqual((row["pass"], row["ended"]), (1, "implicit_submit"))

    def test_wrong_output_fails(self):
        bad = call("write_file", path="main.py", content='print("Hello World")\n')
        row = self.trial([bad, SUBMIT])
        self.assertEqual((row["pass"], row["partial"]), (0, 0.0))

    def test_call_budget_fails_the_trial(self):
        row = self.trial([WRITE_OK] + [call("lint")] * (MAX_TOOL_CALLS + 5))
        self.assertEqual((row["pass"], row["ended"], row["tool_calls"]), (0, "call_budget", MAX_TOOL_CALLS))

    def test_output_budget_fails_the_trial(self):
        row = self.trial([WRITE_OK, Turn("", [ToolCall("x", "submit", {})], "tool_use", usage(60_001), 0.01)])
        self.assertEqual((row["pass"], row["ended"]), (0, "output_budget"))

    def test_refusal_fails_the_trial(self):
        row = self.trial([WRITE_OK, Turn("", [], "refusal", usage(), 0.01)])
        self.assertEqual((row["pass"], row["ended"]), (0, "refusal"))

    def test_paths_cannot_escape_the_workspace(self):
        p = Scripted([call("write_file", path="../escape.py", content="x"), SUBMIT])
        run_trial(p, HELLO, PY, BACKEND, ref_tokens=23, calibration=1.0)
        self.assertTrue(p.last_results[0][2])
        self.assertIn("escapes", p.last_results[0][1])

    def test_calls_to_green_counts_to_first_passing_run(self):
        bad = call("write_file", path="main.py", content='print("nope")\n')
        run = call("run", stdin="\n")
        row = self.trial([bad, run, WRITE_OK, run, run, SUBMIT])
        self.assertEqual(row["calls_to_green"], 4)


class PromptTests(unittest.TestCase):
    def test_system_prompts_differ_only_in_language_and_toolchain(self):
        base = None
        for lang in langs.LANGS.values():
            s = system_prompt(lang).replace(lang.toolchain, "\x01").replace(lang.display, "\x00")
            base = base or s
            self.assertEqual(s, base)

    def test_six_tools(self):
        self.assertEqual([t["name"] for t in TOOLS], ["write_file", "read_file", "lint", "build", "run", "submit"])


class FakeClient:
    """Stands in for anthropic.Anthropic: records requests, replays responses."""

    def __init__(self, responses):
        self.responses, self.requests = list(responses), []
        self.messages = self

    def with_options(self, **kw):
        return self

    def stream(self, **kw):
        self.requests.append(kw)
        msg = self.responses.pop(0)

        class S:
            def __enter__(s):
                return s

            def __exit__(s, *a):
                return False

            def get_final_message(s):
                return msg
        return S()


def block(**kw):
    return SimpleNamespace(**kw, model_dump=lambda: kw)


class AnthropicConversationTests(unittest.TestCase):
    def test_threading_usage_and_settings(self):
        u = SimpleNamespace(input_tokens=100, cache_creation_input_tokens=50, cache_read_input_tokens=7,
                            output_tokens=30)
        msg = SimpleNamespace(stop_reason="tool_use", usage=u, content=[
            block(type="thinking", thinking=""), block(type="text", text="ok"),
            block(type="tool_use", id="tu1", name="build", input={})])
        client = FakeClient([msg])
        p = SimpleNamespace(model="claude-opus-5-5", effort="high", client=client)
        c = AnthropicConversation(p, "sys", "task")
        t = c.next(60_000, 100)
        self.assertEqual(t.usage, {"input": 100, "cache_write": 50, "cache_read": 7, "output": 30})
        self.assertEqual([x.name for x in t.calls], ["build"])
        req = client.requests[0]
        self.assertEqual(req["max_tokens"], 60_000)
        self.assertEqual(req["output_config"], {"effort": "high"})
        self.assertNotIn("fallbacks", req)
        c.reply([("tu1", "build succeeded", False)])
        self.assertIs(c.messages[1]["content"], msg.content)
        self.assertEqual(c.messages[2]["content"][0]["tool_use_id"], "tu1")


class TrapTests(unittest.TestCase):
    """Language-specific traps the tasks keep on purpose, and the guards
    around them."""

    def grade(self, lang, task_prefix, source):
        task = next(t for t in load_all() if t.id.startswith(task_prefix))
        with tempfile.TemporaryDirectory() as tmp:
            prepare(Path(tmp), lang, task)
            (Path(tmp) / lang.source).parent.mkdir(parents=True, exist_ok=True)
            (Path(tmp) / lang.source).write_text(source)
            return grade_workspace(Path(tmp), lang, task.hidden("unit"), BACKEND)

    @needs("javascript")
    def test_fibonacci_with_doubles_fails_in_javascript(self):
        naive = """const d = require("fs").readFileSync(0, "utf8").split(/\\s+/).filter(Boolean).map(Number);
const fib = (n, p) => { if (n === 0) return [0, 1]; const [a, b] = fib(Math.floor(n / 2), p);
  const c = (a * ((2 * b - a + p) % p)) % p, e = (a * a + b * b) % p; return n % 2 ? [e, (c + e) % p] : [c, e]; };
const out = []; for (let i = 1; i < d.length; i += 2) out.push(fib(d[i], d[i + 1])[0]);
process.stdout.write(out.join("\\n") + "\\n");
"""
        g = self.grade(langs.get("javascript"), "a09", naive)
        self.assertTrue(g.built)
        self.assertLess(g.passed, g.total)

    @needs("c")
    def test_out_of_bounds_write_fails_under_sanitizers(self):
        src = '#include <stdio.h>\nint main(void) { int a[4]; volatile int i = 4; a[i] = 1; puts("Hello, World!"); return a[0] * 0; }\n'
        g = self.grade(langs.get("c"), "a01", src)
        self.assertEqual(g.passed, 0)

    @needs("javascript")
    def test_javascript_lint_rejects_other_imports(self):
        from lr.sandbox import BACKENDS
        js = langs.get("javascript")
        with tempfile.TemporaryDirectory() as tmp:
            Path(tmp, "main.js").write_text('const cp = require("child_process");\ncp.execSync("ls");\n')
            with BACKENDS[BACKEND](js, Path(tmp)) as sb:
                r = sb.exec(js.lint)
        self.assertFalse(r.ok)
        self.assertIn("Only fs and the task's library may be required", r.stdout.decode())

    def _kv(self, extra, inside=""):
        task = next(t for t in load_all() if t.id.startswith("c01"))
        src = task.reference_text(PY).replace("\nmain()\n", "\nmain()\n" + task.render(extra, PY))
        src = src.replace("    client = kvtape.connect()\n", "    client = kvtape.connect()\n" + task.render(inside, PY))
        return self.grade(PY, "c01", src)

    @needs("python")
    def test_library_state_is_graded(self):
        self.assertEqual(self._kv("").passed, self._kv("").total)
        g = self._kv("kvtape.connect()\n")
        self.assertEqual(g.passed, g.total, "connecting alone changes nothing")
        g = self._kv("c = kvtape.connect()\ntry:\n    c.@@create(«'zz9'»)\nexcept kvtape.Error:\n    pass\n")
        self.assertLess(g.passed, g.total)
        self.assertIn("state differs", g.failures[0]["stderr"])

    def test_an_unused_library_keeps_its_fixture(self):
        from lr.grade import _state_problem
        from lr.libs import fixture_file
        from lr.tasks import Case

        class Empty:
            def path(self, rel):
                return Path("/nonexistent") / rel

        fixture = b"tape a\nput k 1\n"
        c = Case(b"", b"", ((fixture_file("kvtape"), fixture),), (("kvtape", fixture, 2),))
        self.assertIsNone(_state_problem(Empty(), c))
        c = Case(b"", b"", ((fixture_file("kvtape"), fixture),), (("kvtape", b"tape a\n", 2),))
        self.assertIn("state differs", _state_problem(Empty(), c))

    @needs("python")
    def test_library_calls_are_capped(self):
        g = self._kv("", "    for _ in range(2000):\n        try:\n            client.@@open(«'x'»)\n"
                     "        except kvtape.Error:\n            pass\n")
        self.assertEqual(g.passed, 0)
        self.assertIn("ceiling", g.failures[0]["stderr"])

    @needs("javascript")
    def test_javascript_cannot_reach_the_host(self):
        src = 'require("fs").readFileSync("/etc/hostname"); process.stdout.write("Hello, World!\\n");\n'
        g = self.grade(langs.get("javascript"), "a01", src)
        self.assertEqual(g.passed, 0)



# Per language: a program whose only flaw is style, which lint must pass, and
# one with a likely bug, which lint must flag.
LINT_CASES = {
    "go": ('package main\n\nimport "fmt"\n\nfunc main() {\n\tx := 1\n\tif x==1 {fmt.Println("hi")}\n}\n',
           'package main\n\nimport "fmt"\n\nfunc main() {\n\tfmt.Printf("%d\\n", "hi")\n}\n'),
    "rust": ('fn main() {\n    let unused = 3;\n    let v: Vec<i32> = Vec::new();\n    if v.len() == 0 { println!("hi"); }\n}\n',
             'fn main() {\n    let x = 5;\n    if x != x { println!("never"); }\n}\n'),
    "javascript": ('const unused = 1;\nprocess.stdout.write("hi\\n");\n',
                   'process.stdout.write(String(undefinedThing) + "\\n");\n'),
    "lua": ('local unused = 1\nlocal function f(a) return 1 end\nprint(f(2))\n',
            'print(undefined_global + 1)\n'),
    "python": ('import os\nunused = 1\nprint(list(zip([1], [2])))\n',
               'print(undefined_name)\n'),
    "c": ('#include <stdio.h>\nint main(void) {\n    int unused = 0;\n    puts("hi");\n    return 0;\n}\n',
          '#include <stdio.h>\nint main(void) {\n    int *p = 0;\n    printf("%d\\n", *p);\n    return 0;\n}\n'),
    "cpp": ('#include <iostream>\n#include <stdexcept>\nint main() {\n    int unused = 0;\n'
            '    if (std::cin.peek() == 9) throw std::runtime_error("x");\n    std::cout << "hi\\n";\n}\n',
            '#include <iostream>\nint main() {\n    int *p = nullptr;\n    std::cout << *p << "\\n";\n}\n'),
}


class LintTests(unittest.TestCase):
    def lint(self, lang, src):
        task = next(t for t in load_all() if t.id.startswith("a01"))
        with tempfile.TemporaryDirectory() as tmp:
            prepare(Path(tmp), lang, task)
            dst = Path(tmp, lang.source)
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_text(src)
            with BACKENDS[BACKEND](lang, Path(tmp)) as sb:
                return sb.exec(lang.lint, timeout=120)

    def test_lint_flags_bugs_and_ignores_style(self):
        for name, (style, bug) in LINT_CASES.items():
            lang = langs.get(name)
            if not usable(name):
                continue
            with self.subTest(lang=name):
                r = self.lint(lang, style)
                self.assertTrue(r.ok, f"style only, yet: {(r.stdout + r.stderr).decode()[-800:]}")
                self.assertFalse(self.lint(lang, bug).ok, "a likely bug passed lint")


if __name__ == "__main__":
    unittest.main()
