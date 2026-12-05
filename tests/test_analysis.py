import math
import random
import unittest

from lr import analysis as A


def rows(run, lang, rates, trials=5, seed=0, families=None, ref=100, out=300, cost=0.01):
    rng = random.Random(seed)
    res = []
    for n, rate in enumerate(rates):
        task = f"t{n:02d}"
        for i in range(trials):
            p = int(rng.random() < rate)
            res.append({"run": run, "lang": lang, "task": task, "tier": "A",
                        "family": (families or {}).get(task, task), "trial": i, "pass": p,
                        "partial": float(p), "first_build_ok": 1, "calls_to_green": 3, "lint_clean": 1,
                        "tokens_output": out, "ref_tokens": ref, "ref_bytes": ref * 3, "bloat": 1.0,
                        "cost_usd": cost, "model_seconds": 2.0, "tool_time": 1.0, "model": "m",
                        "provider": "p", "effort": "default", "backend": "docker"})
    return res


class AnalysisTests(unittest.TestCase):
    def test_clear_gap_is_detected(self):
        a = rows("r", "go", [0.9] * 30, seed=1)
        b = rows("r", "rust", [0.3] * 30, seed=2)
        c = A.compare(a, b, "Go", "Rust")
        self.assertEqual(c["verdict"], "Go is better")
        self.assertGreater(c["lo"], 0)

    def test_no_gap_is_not_a_verdict(self):
        rates = [random.Random(n).random() for n in range(30)]
        a = rows("r", "go", rates, seed=1)
        b = rows("r", "rust", rates, seed=1)
        c = A.compare(a, b, "Go", "Rust")
        self.assertEqual(c["gap"], 0)
        self.assertEqual(c["verdict"], "no detectable difference")

    def test_noise_without_a_true_gap_rarely_gives_a_verdict(self):
        verdicts = 0
        for s in range(20):
            rates = [0.5] * 20
            c = A.compare(rows("r", "go", rates, seed=s), rows("r", "rust", rates, seed=100 + s), "Go", "Rust")
            verdicts += c["verdict"] != "no detectable difference"
        self.assertLessEqual(verdicts, 3)

    def test_correlated_families_widen_the_interval(self):
        rates = [0.95 if (n // 5) % 2 else 0.05 for n in range(20)]
        fam = {f"t{n:02d}": f"lib{n // 5}" for n in range(20)}
        indep = A.compare(rows("r", "go", rates, trials=1, seed=3), rows("r", "rust", [0.5] * 20, trials=1, seed=4))
        clustered = A.compare(rows("r", "go", rates, trials=1, seed=3, families=fam),
                              rows("r", "rust", [0.5] * 20, trials=1, seed=4, families=fam))
        self.assertEqual(clustered["families"], 4)
        self.assertGreater(clustered["hi"] - clustered["lo"], indep["hi"] - indep["lo"])

    def test_resistance_counts_failed_tokens_on_top_only(self):
        rs = rows("r", "go", [1.0, 0.0], trials=1, ref=100, out=250)
        self.assertEqual(A.resistance(rs), 500 / 100)
        self.assertTrue(math.isinf(A.resistance(rows("r", "go", [0.0], trials=1))))

    def test_scores_and_path_of_least_resistance(self):
        rs = rows("r", "go", [1.0] * 4, out=200) + rows("r", "python", [1.0] * 4, out=120)
        sc = A.scores(rs, "r")
        self.assertEqual(sc["go"]["score"], 1.0)
        plr = A.path_of_least_resistance(rs, "r")
        self.assertEqual((plr["best"], plr["decided"]), ("python", True))

    def test_close_resistance_is_not_a_verdict(self):
        rs = rows("r", "go", [1.0] * 10, trials=1, out=238) + rows("r", "rust", [1.0] * 10, trials=1, out=243)
        rs[3]["tokens_output"] = 400
        plr = A.path_of_least_resistance(rs, "r")
        self.assertEqual(plr["best"], "rust")
        self.assertFalse(plr["decided"])
        self.assertEqual(plr["tied"], ["go"])

    def test_harness_errors_are_dropped(self):
        import json
        import tempfile
        rs = rows("r", "go", [1.0] * 2, trials=1)
        rs[0]["ended"] = "harness_error"
        with tempfile.NamedTemporaryFile("w", suffix=".jsonl", delete=False) as f:
            f.write("".join(json.dumps(r) + "\n" for r in rs))
        dropped = []
        self.assertEqual(len(A.load_rows([f.name], dropped)), 1)
        self.assertEqual(len(dropped), 1)

    def test_versions_pair_by_cell(self):
        new = rows("new", "go", [0.9] * 20, seed=5) + rows("new", "lua", [0.9] * 20, seed=6)
        old = rows("old", "go", [0.2] * 20, seed=7) + rows("old", "lua", [0.2] * 20, seed=8)
        v = A.compare_versions(new, old, "new", "old")
        self.assertEqual(v["cells"], 40)
        self.assertEqual(v["verdict"], "new is better")
        self.assertEqual(set(v["per_lang"]), {"go", "lua"})

    def test_headline_weighs_tiers_equally_and_leaves_out_tier_a(self):
        def tier(rs, t, prefix):
            for r in rs:
                r["tier"], r["task"], r["family"] = t, prefix + r["task"], prefix + r["family"]
            return rs
        # Tier B: 10 tasks all passing; tier C: 2 tasks all failing; tier A failing too.
        rs = (tier(rows("r", "go", [1.0] * 10, trials=1), "B", "b")
              + tier(rows("r", "go", [0.0] * 2, trials=1), "C", "c")
              + tier(rows("r", "go", [0.0] * 5, trials=1), "A", "a"))
        h = A.headline(rs)
        self.assertEqual(h["tiers"], ["B", "C"])
        self.assertAlmostEqual(h["score"], 0.5)
        self.assertEqual(h["tasks"], 12)
        self.assertEqual(A.headline(tier(rows("r", "go", [1.0] * 3, trials=1), "A", "a"))["tiers"], ["A"])

    def test_every_language_counts_once_per_task(self):
        rs = rows("r", "go", [1.0], trials=9) + rows("r", "lua", [0.0], trials=1)
        self.assertAlmostEqual(A.headline(rs)["score"], 0.5)

    def test_interval_narrows_with_more_tasks(self):
        def width(n):
            h = A.headline(rows("r", "go", [0.5] * n, trials=4, seed=n))
            return h["hi"] - h["lo"]
        self.assertLess(width(80), width(10))

    def test_language_spread_names_best_and_worst(self):
        rs = rows("r", "go", [1.0] * 20, trials=2) + rows("r", "lua", [0.0] * 20, trials=2) \
            + rows("r", "c", [0.6] * 20, trials=2, seed=3)
        sp = A.language_scores(rs)["spread"]
        self.assertEqual((sp["best"], sp["worst"]), ("go", "lua"))
        self.assertAlmostEqual(sp["gap"], 1.0)
        self.assertGreater(sp["lo"], 0)

    def test_bootstrap_is_reproducible(self):
        a, b = rows("r", "go", [0.6] * 12, seed=9), rows("r", "c", [0.4] * 12, seed=10)
        self.assertEqual(A.compare(a, b), A.compare(a, b))


if __name__ == "__main__":
    unittest.main()
