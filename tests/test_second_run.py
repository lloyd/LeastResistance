"""What four models' runs found: stdin races, budgets that timed the
hardware, misnamed endings, a hidden missing newline, thin run metadata,
leaked containers, narrow task prefixes, and efficiency kept out of the
headline."""
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from lr import analysis as A
from lr import langs, sandbox
from lr.providers import ContextBudget, ReferenceProvider
from lr.sandbox import Result
from lr.tasks import load_all, select
from lr.trial import _result, ending_for, run_trial

from .backend import BACKEND, needs
from .test_analysis import rows as make_rows
from .test_harness import SUBMIT, WRITE_OK, Scripted, call


class StdinTests(unittest.TestCase):
    def test_docker_stdin_comes_from_a_file_not_a_pipe(self):
        seen = {}
        with tempfile.TemporaryDirectory() as tmp:
            sb = sandbox.DockerSandbox(langs.get("python"), Path(tmp))
            sb.rt, sb.name = "docker", "lr-test"

            def fake(argv, stdin, timeout):
                feed = argv[-1].rsplit("/work/", 1)[1]
                seen.update(argv=argv, stdin=stdin, data=(Path(tmp) / feed).read_bytes())
                return Result(b"", b"", 0, False, 0.0)
            with mock.patch("lr.sandbox._run", fake):
                sb.exec("python3 main.py", stdin=b"case\n")
            left = list(Path(tmp).iterdir())
        self.assertNotIn("-i", seen["argv"])
        self.assertIsNone(seen["stdin"])
        self.assertEqual(seen["data"], b"case\n")
        self.assertTrue(seen["argv"][-1].startswith("(python3 main.py) < /work/.lr-stdin-"))
        self.assertEqual(left, [], "the stdin file is removed after the command")


class EndingTests(unittest.TestCase):
    def test_context_overflow_is_a_budget(self):
        self.assertEqual(ending_for(RuntimeError("prompt is too long: 136539 tokens > 131072 maximum"), 30),
                         "context_budget")
        self.assertEqual(ending_for(ContextBudget("full"), 30), "context_budget")

    def test_deadline_is_a_time_budget(self):
        self.assertEqual(ending_for(TimeoutError("deadline"), 30), "time_budget")
        self.assertEqual(ending_for(RuntimeError("read timed out"), 3 * 60 * 60), "time_budget")

    def test_an_outage_is_still_a_provider_error(self):
        self.assertEqual(ending_for(RuntimeError("503 service unavailable"), 30), "provider_error")

    @needs("python")
    def test_tool_time_not_model_time_is_budgeted(self):
        slow = Scripted([WRITE_OK, SUBMIT])
        # Model time is free: a slow model still passes.
        row = run_trial(slow, load_all()[0], langs.get("python"), BACKEND, ref_tokens=23, calibration=1.0)
        self.assertEqual((row["pass"], row["ended"]), (1, "submit"))
        with mock.patch("lr.trial.MAX_TOOL_SECONDS", 0):
            row = run_trial(Scripted([WRITE_OK, call("lint"), SUBMIT]), load_all()[0], langs.get("python"),
                            BACKEND, ref_tokens=23, calibration=1.0)
        self.assertEqual((row["pass"], row["ended"]), (0, "time_budget"))

    def test_context_window_stop_is_a_budget(self):
        from lr.providers import Turn
        full = Turn("", [], "model_context_window_exceeded", {"input": 1, "cache_write": 0, "cache_read": 0,
                                                              "output": 1}, 0.01)
        if not BACKEND:
            self.skipTest("no backend")
        row = run_trial(Scripted([WRITE_OK, full]), load_all()[0], langs.get("python"), BACKEND,
                        ref_tokens=23, calibration=1.0)
        self.assertEqual(row["ended"], "context_budget")


class NewlineTests(unittest.TestCase):
    def test_a_missing_final_newline_is_shown(self):
        self.assertIn("(no trailing newline)", _result(Result(b"1\n2", b"", 0, False, 0.0)))
        self.assertNotIn("(no trailing newline)", _result(Result(b"1\n2\n", b"", 0, False, 0.0)))
        self.assertNotIn("(no trailing newline)", _result(Result(b"", b"", 0, False, 0.0)))

    def test_the_prompt_asks_for_it(self):
        from lr.prompt import system_prompt
        self.assertIn("the last one included, ends with a newline", system_prompt(langs.get("go")))
        self.assertIn("minutes of tool time", system_prompt(langs.get("go")))


class MetaTests(unittest.TestCase):
    @needs("python")
    def test_meta_says_what_ran(self):
        from lr.run import run
        with tempfile.TemporaryDirectory() as tmp, mock.patch("lr.run.OUT_DIR", Path(tmp)), \
                mock.patch.dict("os.environ", {"LR_SEED": "unit"}):
            task = next(t for t in load_all() if t.id.startswith("a02"))
            run(ReferenceProvider(), [task], [langs.get("python")], 1, BACKEND, "unit", jobs=1)
            meta = json.loads((Path(tmp) / "runs" / "unit" / "meta.json").read_text())
        self.assertEqual(meta["provider_base"], "reference")
        self.assertIn(meta["runtime"], ("docker", "podman", "host"))
        for k in ("commit", "seed_key", "provider", "backend"):
            self.assertIn(k, meta)


class SweepTests(unittest.TestCase):
    def test_only_this_host_s_dead_runs_are_swept(self):
        dead = 2 ** 22 + 12345
        ps = (f"aaa {sandbox.HOST}:{dead}\n"
              f"bbb {sandbox.HOST}:{os.getpid()}\n"
              f"ccc otherhost:{dead}\n"
              f"ddd \n")
        calls = []

        def fake(argv, **kw):
            calls.append(argv)
            return mock.Mock(stdout=ps if argv[1] == "ps" else "")
        with mock.patch("lr.sandbox.subprocess.run", fake), mock.patch("lr.sandbox._alive",
                                                                       lambda pid: pid != dead):
            self.assertEqual(sandbox.sweep_stale(), 1)
        self.assertEqual(calls[-1][1:], ["rm", "-f", "aaa"])

    def test_containers_are_labelled_and_end_by_themselves(self):
        with tempfile.TemporaryDirectory() as tmp:
            sb = sandbox.DockerSandbox(langs.get("python"), Path(tmp))
            seen = {}
            with mock.patch("lr.sandbox._run", lambda argv, *a: seen.setdefault("argv", argv) and
                            Result(b"", b"", 0, False, 0.0)):
                sb.start()
        argv = seen["argv"]
        self.assertIn(f"{sandbox.LABEL}={sandbox.HOST}:{os.getpid()}", argv)
        self.assertEqual(argv[-2:], ["sleep", str(sandbox.LIFETIME)])


class PrefixTests(unittest.TestCase):
    def test_any_prefix_of_an_id_selects(self):
        self.assertEqual([t.id[:3] for t in select(["c0"])], [f"c0{n}" for n in range(1, 10)])
        self.assertEqual([t.id for t in select(["a01"])], ["a01-hello"])
        self.assertEqual({t.tier for t in select(["D"])}, {"D"})
        self.assertEqual(len(select(["d16-x-camp"])), 1)
        with self.assertRaises(SystemExit):
            select(["zz"])


class EfficiencyTests(unittest.TestCase):
    def test_headline_pairs_score_with_efficiency(self):
        from lr.report import headline_lines
        rs = make_rows("r", "go", [0.8] * 20, out=600)
        text = "\n".join(headline_lines(rs))
        self.assertIn("**Efficiency: ", text)
        self.assertIn("cost per pass", text)

    def test_compare_separates_equal_pass_rates_by_efficiency(self):
        rates = [0.9] * 30
        lean = make_rows("r", "go", rates, seed=1, out=300)
        wordy = make_rows("r", "go", rates, seed=1, out=900)
        c = A.compare(wordy, lean, "Haiku", "Sonnet")
        self.assertEqual(c["verdict"], "no detectable difference")
        self.assertGreater(c["eff_lo"], 0)
        self.assertEqual(c["eff_verdict"], "Sonnet is more efficient")
        for r in lean:
            r["run"] = "new"
        for r in wordy:
            r["run"] = "old"
        v = A.compare_versions(lean, wordy, "new", "old")
        self.assertEqual(v["eff_verdict"], "new is more efficient")


class AuditTests(unittest.TestCase):
    def test_identical_failures_in_three_languages_are_listed(self):
        def row(task, lang, passed, ok=0):
            return {"task": task, "lang": lang, "pass": ok, "ended": "submit", "hidden_passed": passed,
                    "hidden_total": 40}
        rs = [row("c28", l, 17) for l in ("go", "rust", "lua")] + [row("c28", "python", 40, 1)]
        rs += [row("b20", "go", 27), row("b20", "rust", 27), row("b20", "lua", 30)]
        found = A.identical_failures(rs)
        self.assertEqual([(d["task"], d["passed"], d["langs"]) for d in found],
                         [("c28", 17, ["go", "lua", "rust"])])


if __name__ == "__main__":
    unittest.main()
