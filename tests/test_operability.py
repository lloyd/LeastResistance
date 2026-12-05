import dataclasses
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

from lr import analysis as A
from lr import langs, sandbox
from lr.providers import AnthropicProvider, Provider, ReferenceProvider, load_class, make, parse_opts
from lr.sandbox import Result, harness_fault
from lr.tasks import load_all
from lr.trial import run_trial

from .backend import BACKEND, needs

HELLO = load_all()[0]


def res(code, err):
    return Result(b"", err.encode(), code, False, 0.1)


class FaultTests(unittest.TestCase):
    def test_missing_tool_is_a_harness_fault(self):
        self.assertEqual(harness_fault(res(127, "sh: 1: ruff: not found\n")), "ruff: not found")
        self.assertEqual(harness_fault(res(127, "/bin/sh: eslint: command not found\n")), "eslint: not found")
        self.assertIsNotNone(harness_fault(res(125, "Error response from daemon: no such container")))

    def test_missing_program_is_the_model_s_fault(self):
        self.assertIsNone(harness_fault(res(127, "sh: 1: ./main: not found\n")))
        self.assertIsNone(harness_fault(res(1, "error[E0425]: cannot find value `x`\n")))
        self.assertIsNone(harness_fault(res(127, "")))

    @needs("python")
    def test_missing_linter_ends_in_harness_error_not_a_failure(self):
        broken = dataclasses.replace(langs.get("python"), lint="no-such-linter-lr main.py")
        row = run_trial(ReferenceProvider(), HELLO, broken, BACKEND, ref_tokens=23, calibration=1.0)
        self.assertEqual(row["ended"], "harness_error")
        self.assertIsNone(row["lint_clean"])
        self.assertIn("no-such-linter-lr", row["error"])

    def test_harness_errors_are_left_out_of_scores(self):
        rows = [{"run": "r", "task": "a01-hello", "lang": "go", "trial": 0, "pass": 0, "ended": "harness_error"}]
        dropped = []
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp, "trials.jsonl")
            p.write_text("\n".join(json.dumps(r) for r in rows) + "\n")
            self.assertEqual(A.load_rows([str(p)], dropped), [])
        self.assertEqual(len(dropped), 1)


class RuntimeTests(unittest.TestCase):
    def test_podman_keeps_the_user_namespace(self):
        with mock.patch.dict("os.environ", {"LR_RUNTIME": "podman"}):
            self.assertEqual(sandbox.runtime(), "podman")
            self.assertEqual(sandbox.user_args("podman"), ["--userns=keep-id"])
        self.assertEqual(sandbox.user_args("docker")[0], "--user")

    def test_runtime_is_named_by_what_answers(self):
        sandbox._RUNTIME_NAMES.clear()
        podman = SimpleNamespace(stdout="podman version 5.2.0\n", stderr="", returncode=0)
        with mock.patch("subprocess.run", return_value=podman), mock.patch.dict("os.environ", {"LR_RUNTIME": "docker"}):
            self.assertEqual(sandbox.runtime_name(), "podman")
        sandbox._RUNTIME_NAMES.clear()

    def test_unknown_runtime_is_refused(self):
        with mock.patch.dict("os.environ", {"LR_RUNTIME": "lxc"}), self.assertRaises(SystemExit):
            sandbox.runtime()

    def test_build_options_reach_the_build(self):
        seen = []
        with mock.patch("subprocess.run", side_effect=lambda argv, **kw: seen.append(argv)), \
                mock.patch.dict("os.environ", {"HTTPS_PROXY": "http://127.0.0.1:3128", "LR_RUNTIME": "docker"}):
            sandbox.build_images([langs.get("go")], quiet=True, network="host", proxy=True,
                                 registry="mirror.example/hub")
        argv = " ".join(seen[0])
        for want in ("--network host", "REGISTRY=mirror.example/hub", "HTTPS_PROXY=http://127.0.0.1:3128"):
            self.assertIn(want, argv)


class Gateway(AnthropicProvider):
    pass


class Plugin(Provider):
    name = "plugin"

    def __init__(self, model="m", effort=None, flavor="plain"):
        super().__init__(model, effort)
        self.flavor = flavor


class ProviderTests(unittest.TestCase):
    def test_plugins_load_by_module_and_by_file(self):
        self.assertIs(load_class("tests.test_operability:Plugin"), Plugin)
        p = make("tests.test_operability:Plugin", None, None, parse_opts(["flavor=spicy"]))
        self.assertEqual((p.model, p.flavor), ("m", "spicy"))
        with tempfile.TemporaryDirectory() as tmp:
            f = Path(tmp, "mine.py")
            f.write_text("from lr.providers import Provider\nclass Mine(Provider):\n    name = 'mine'\n")
            self.assertEqual(load_class(f"{f}:Mine").name, "mine")
        with self.assertRaises(SystemExit):
            load_class("json:JSONDecoder")

    def test_plugins_are_named_by_their_spec(self):
        p = make("tests.test_operability:Plugin", None, None)
        self.assertEqual((p.name, p.base_name()), ("tests.test_operability:Plugin", "plugin"))
        with mock.patch.dict("os.environ", {"ANTHROPIC_API_KEY": "x"}):
            g = make("tests.test_operability:Gateway", "m", None)
            a = make("anthropic", "m", None)
        self.assertEqual((g.name, g.base_name()), ("tests.test_operability:Gateway", "anthropic"))
        self.assertEqual((a.name, a.base_name()), ("anthropic", "anthropic"))

    def test_one_response_never_asks_past_its_cap(self):
        with mock.patch.dict("os.environ", {"ANTHROPIC_API_KEY": "x"}):
            p = AnthropicProvider(turn_tokens="1000")
        seen = {}

        def create(**kw):
            seen.update(kw)
            raise RuntimeError("stop here")
        client = SimpleNamespace(messages=SimpleNamespace(stream=create))
        with mock.patch.object(p.client, "with_options", return_value=client), self.assertRaises(RuntimeError):
            p.conversation("s", "u", {}).next(500_000, 60)
        self.assertEqual(seen["max_tokens"], 1000)

    def test_repeated_options_collect(self):
        self.assertEqual(parse_opts(["header=A: 1", "header=B: 2", "base_url=http://x"]),
                         {"header": ["A: 1", "B: 2"], "base_url": "http://x"})

    def test_gateway_headers_reach_the_client(self):
        with mock.patch.dict("os.environ", {"ANTHROPIC_API_KEY": "x"}):
            p = AnthropicProvider(base_url="https://gw.example", header=["X-Team: lr", "X-Env: dev"])
        self.assertEqual(str(p.client.base_url).rstrip("/"), "https://gw.example")
        self.assertEqual(p.client.default_headers["X-Team"], "lr")
        self.assertEqual(p.client.default_headers["X-Env"], "dev")

    def test_token_count_falls_back_to_a_probe_request(self):
        with mock.patch.dict("os.environ", {"ANTHROPIC_API_KEY": "x"}):
            p = AnthropicProvider()

        def refuse(**kw):
            raise RuntimeError("400 count_tokens is not supported here")

        def create(**kw):
            self.assertEqual(kw["max_tokens"], 16)
            return SimpleNamespace(usage=SimpleNamespace(input_tokens=8 + len(kw["messages"][0]["content"])))
        p.client = SimpleNamespace(messages=SimpleNamespace(count_tokens=refuse, create=create))
        self.assertEqual(p.count_tokens("hello"), 5)
        self.assertEqual(p.token_count, "probe")

    def test_api_only_token_count_does_not_fall_back(self):
        with mock.patch.dict("os.environ", {"ANTHROPIC_API_KEY": "x"}):
            p = AnthropicProvider(token_count="api")

        def refuse(**kw):
            raise RuntimeError("400")
        p.client = SimpleNamespace(messages=SimpleNamespace(count_tokens=refuse, create=None))
        with self.assertRaises(RuntimeError):
            p.count_tokens("hello")



class IntegrityTests(unittest.TestCase):
    def test_runs_refuse_the_public_seed(self):
        from lr import cli
        env = {k: v for k, v in __import__("os").environ.items() if k != "LR_SEED"}
        with mock.patch.dict("os.environ", env, clear=True), self.assertRaises(SystemExit) as e, \
                mock.patch("sys.argv", ["lr", "run", "--provider", "reference", "--tasks", "a01"]):
            cli.main()
        self.assertIn("LR_SEED", str(e.exception))

    def test_public_seed_runs_are_marked(self):
        from lr.report import caveats
        from lr.tasks import seed_key
        rows = [{"seed_key": seed_key("dev"), "commit": "abc"}, {"seed_key": seed_key("dev"), "commit": "def-dirty"}]
        notes = " ".join(caveats(rows))
        for want in ("public seed", "2 harness commits", "uncommitted"):
            self.assertIn(want, notes)
        self.assertEqual(caveats([{"seed_key": seed_key("secret"), "commit": "abc"}]), [])

    def test_output_budget_grows_with_the_largest_reference(self):
        from lr.prompt import MAX_OUTPUT_TOKENS, output_budget, system_prompt
        from lr.run import task_budget
        self.assertEqual(output_budget(100), MAX_OUTPUT_TOKENS)
        self.assertEqual(output_budget(11_000), 132_000)
        self.assertIn("132,000 output tokens", system_prompt(langs.get("go"), 132_000))
        t = next(t for t in load_all() if t.id.startswith("c60"))
        sizes = {lang: len(t.reference_text(langs.get(lang))) for lang in langs.LANGS}
        fake = SimpleNamespace(tokenizer="chars", count_tokens=len)
        with tempfile.TemporaryDirectory() as tmp, mock.patch("lr.run.OUT_DIR", Path(tmp)):
            self.assertEqual(task_budget(fake, t), output_budget(max(sizes.values())))

    def test_grading_failures_show_expected_and_actual(self):
        from lr.grade import run_cases
        from lr.tasks import Case

        class Sandbox:
            def path(self, rel):
                return Path("/nonexistent") / rel

            def exec(self, cmd, stdin=b"", timeout=None, env=None):
                return Result(b"wrong\n", b"", 0, False, 0.1)
        passed, failures = run_cases(Sandbox(), langs.get("python"), [Case(b"in\n", b"right\n")])
        self.assertEqual(passed, 0)
        f = failures[0]
        self.assertEqual((f["input"], f["expected"], f["actual"], f["reason"]),
                         ("in\n", "right\n", "wrong\n", "stdout differs"))

    @needs("python")
    def test_rows_record_provenance_and_diagnostics(self):
        from lr.run import run
        with tempfile.TemporaryDirectory() as tmp, mock.patch("lr.run.OUT_DIR", Path(tmp)), \
                mock.patch.dict("os.environ", {"LR_SEED": "unit"}):
            task = next(t for t in load_all() if t.id.startswith("a02"))
            [row] = run(ReferenceProvider(), [task], [langs.get("python")], 1, BACKEND, "unit", jobs=1)
            transcript = json.loads(next(Path(tmp).rglob("transcripts/*.json")).read_text())
        self.assertTrue(row["commit"])
        self.assertEqual(row["provider_base"], "reference")
        self.assertGreaterEqual(row["output_budget"], 60_000)
        self.assertIn(row["runtime"], ("docker", "podman", "host"))
        self.assertIn("lint", transcript)
        self.assertIn("build_log", transcript)


if __name__ == "__main__":
    unittest.main()
