import json
import math
import random
from collections import defaultdict
from pathlib import Path

from .langs import LANGS
from .tasks import OUT_DIR

DRAWS = 10_000
SEED = 20261205
LEVEL = 0.95


def harness_errors(rows) -> int:
    return sum(1 for r in rows if r.get("ended") == "harness_error")


def load_rows(sources: list[str], dropped: list | None = None) -> list[dict]:
    """Rows from run ids, run directories or trials.jsonl files. Rows where the
    harness failed are not evidence about the model, so they are dropped and,
    if a list is given, collected there."""
    rows = []
    for s in sources:
        p = Path(s)
        if not p.exists():
            p = OUT_DIR / "runs" / s
        if p.is_dir():
            p = p / "trials.jsonl"
        if not p.exists():
            raise SystemExit(f"no trial rows at {p}")
        rows += [json.loads(line) for line in p.read_text().splitlines() if line.strip()]
    seen, unique = set(), []
    for r in rows:
        if r.get("ended") == "harness_error":
            if dropped is not None:
                dropped.append(r)
            continue
        k = (r["run"], r["task"], r["lang"], r["trial"])
        if k not in seen:
            seen.add(k)
            unique.append(r)
    return unique


def select(rows, run=None, lang=None):
    return [r for r in rows if (run is None or r["run"] == run) and (lang is None or r["lang"] == lang)]


def _mean(xs):
    xs = [x for x in xs if x is not None]
    return sum(xs) / len(xs) if xs else None


def by_task(rows) -> dict:
    """Mean pass rate per task, over its trials."""
    acc = defaultdict(list)
    for r in rows:
        acc[r["task"]].append(r["pass"])
    return {t: sum(v) / len(v) for t, v in acc.items()}


def resistance(rows):
    """All output tokens spent, over the reference tokens of the trials that
    passed: failed trials add to the top and nothing to the bottom."""
    bottom = sum(r["ref_tokens"] for r in rows if r["pass"])
    return sum(r["tokens_output"] for r in rows) / bottom if bottom else math.inf


def cost_per_pass(rows):
    if any(r["cost_usd"] is None for r in rows):
        return None
    passes = sum(r["pass"] for r in rows)
    return sum(r["cost_usd"] for r in rows) / passes if passes else math.inf


# Tier A is a smoke test that every current model passes: it would only
# dilute the score. It counts when a run has nothing else.
SMOKE_TIERS = ("A",)


def scored_tiers(tiers) -> list:
    real = sorted(t for t in tiers if t not in SMOKE_TIERS)
    return real or sorted(tiers)


def by_cell_task(rows) -> dict:
    """Per task, the mean over its languages of each language's mean pass:
    every language counts once however many trials it has."""
    cells = defaultdict(list)
    for r in rows:
        cells[(r["task"], r["lang"])].append(r["pass"])
    per_task = defaultdict(list)
    for (task, _), v in cells.items():
        per_task[task].append(sum(v) / len(v))
    return {t: sum(v) / len(v) for t, v in per_task.items()}


def tier_weighted(values: dict, tier_of: dict, tasks=None):
    """Mean of tier means: every scored tier weighs the same, whatever its
    number of tasks."""
    tiers = defaultdict(list)
    for t in (values if tasks is None else tasks):
        tiers[tier_of[t]].append(values[t])
    use = scored_tiers(tiers)
    means = [sum(tiers[k]) / len(tiers[k]) for k in use if tiers[k]]
    return sum(means) / len(means) if means else None


def headline(rows) -> dict:
    """The one number: tier-weighted pass rate with tier A left out, with a
    bootstrap interval over task families."""
    if not rows:
        return {"score": None, "lo": None, "hi": None, "tasks": 0, "tiers": []}
    values = by_cell_task(rows)
    tier_of = {r["task"]: r["tier"] for r in rows}
    use = scored_tiers({tier_of[t] for t in values})
    tasks = sorted(t for t in values if tier_of[t] in use)
    point, lo, hi = bootstrap(tasks, _families(rows), lambda ts: tier_weighted(values, tier_of, ts))
    return {"score": point, "lo": lo, "hi": hi, "tasks": len(tasks), "tiers": use}


def efficiency(rows) -> dict:
    """The headline's partner: output tokens per reference byte of passed
    work (tokenizer-free, so models compare), with a bootstrap interval over
    task families, and cost per pass. Same tiers as the score."""
    if not rows:
        return {"bytes": None, "lo": None, "hi": None, "cost_per_pass": None}
    tier_of = {r["task"]: r["tier"] for r in rows}
    use = scored_tiers(set(tier_of.values()))
    by = defaultdict(list)
    for r in rows:
        if tier_of[r["task"]] in use:
            by[r["task"]].append(r)
    tasks = sorted(by)

    def stat(ts):
        v = _bytes_resistance([r for t in ts for r in by[t]])
        return v if math.isfinite(v) else None
    point, lo, hi = bootstrap(tasks, _families(rows), stat)
    kept = [r for t in tasks for r in by[t]]
    return {"bytes": point, "lo": lo, "hi": hi, "resistance": resistance(kept),
            "cost_per_pass": cost_per_pass(kept)}


def identical_failures(rows, min_langs=3) -> list[dict]:
    """Tasks where 3 or more languages failed on the same number of hidden
    cases: a shared reading the oracle rejects, so audit the spec first."""
    groups = defaultdict(set)
    for r in rows:
        if not r["pass"] and r.get("ended") in ("submit", "implicit_submit") and r.get("hidden_total"):
            groups[(r["task"], r["hidden_passed"], r["hidden_total"])].add(r["lang"])
    out = [{"task": t, "passed": p, "total": n, "langs": sorted(ls)}
           for (t, p, n), ls in groups.items() if len(ls) >= min_langs]
    return sorted(out, key=lambda d: (-len(d["langs"]), d["task"]))


def language_scores(rows) -> dict:
    """Each language's headline, and the gap from the best language to the
    worst with its interval, paired by task."""
    langs = sorted({r["lang"] for r in rows})
    per = {l: headline(select(rows, lang=l)) for l in langs}
    ranked = [l for l in sorted(per, key=lambda l: -(per[l]["score"] or 0)) if per[l]["score"] is not None]
    spread = {"best": None, "worst": None, "gap": None, "lo": None, "hi": None}
    if len(ranked) >= 2:
        best, worst = ranked[0], ranked[-1]
        vb, vw = by_cell_task(select(rows, lang=best)), by_cell_task(select(rows, lang=worst))
        tier_of = {r["task"]: r["tier"] for r in rows}
        use = scored_tiers({tier_of[t] for t in vb})
        common = sorted(t for t in set(vb) & set(vw) if tier_of[t] in use)

        def gap(ts):
            b, w = tier_weighted(vb, tier_of, ts), tier_weighted(vw, tier_of, ts)
            return None if b is None or w is None else b - w
        point, lo, hi = bootstrap(common, _families(rows), gap)
        spread = {"best": best, "worst": worst, "gap": point, "lo": lo, "hi": hi}
    return {"languages": per, "spread": spread}


def score(rows) -> dict:
    """Aggregates for one run in one language."""
    tasks = by_task(rows)
    tiers = defaultdict(list)
    tier_of = {r["task"]: r["tier"] for r in rows}
    for t, v in tasks.items():
        tiers[tier_of[t]].append(v)
    green = [r["calls_to_green"] for r in rows if r["calls_to_green"] is not None]
    model_s = sum(r["model_seconds"] for r in rows)
    return {
        "tasks": len(tasks), "trials": len(rows),
        "score": tier_weighted(tasks, tier_of),
        "tiers": {k: _mean(v) for k, v in sorted(tiers.items())},
        "partial": _mean(r["partial"] for r in rows),
        "first_build": _mean(r["first_build_ok"] for r in rows),
        "calls_to_green": _mean(green),
        "lint_clean": _mean(r["lint_clean"] for r in rows),
        "resistance": resistance(rows),
        "bytes_resistance": _bytes_resistance(rows),
        "bloat": _mean(r["bloat"] for r in rows if r["pass"]),
        "cost_per_pass": cost_per_pass(rows),
        "model_seconds": _mean(r["model_seconds"] for r in rows),
        "tokens_per_second": sum(r["tokens_output"] for r in rows) / model_s if model_s else None,
        "tool_time": _median([r["tool_time"] for r in rows if r["tool_time"] is not None]),
    }


def _bytes_resistance(rows):
    # The cross-model figure: reference size in bytes is tokenizer-free.
    bottom = sum(r["ref_bytes"] for r in rows if r["pass"])
    return sum(r["tokens_output"] for r in rows) / bottom if bottom else math.inf


def _median(xs):
    xs = sorted(xs)
    if not xs:
        return None
    m = len(xs) // 2
    return xs[m] if len(xs) % 2 else (xs[m - 1] + xs[m]) / 2


def scores(rows, run) -> dict:
    out = {}
    for lang in LANGS:
        sel = select(rows, run, lang)
        if sel:
            out[lang] = score(sel)
    return out


def path_of_least_resistance(rows, run) -> dict:
    """The language with the lowest resistance, named outright only when the
    interval of every other language's resistance minus its own, paired by
    task, lies above zero. Otherwise also the languages it cannot be told from."""
    by_lang = {l: select(rows, run, l) for l in LANGS}
    by_lang = {l: r for l, r in by_lang.items() if r}
    point = {l: resistance(r) for l, r in by_lang.items()}
    finite = {l: v for l, v in point.items() if math.isfinite(v)}
    if not finite:
        return {"best": None, "tied": [], "decided": False, "resistance": point}
    best = min(finite, key=finite.get)
    tied = []
    for l, lrows in by_lang.items():
        if l == best:
            continue
        b_by, l_by = defaultdict(list), defaultdict(list)
        for r in by_lang[best]:
            b_by[r["task"]].append(r)
        for r in lrows:
            l_by[r["task"]].append(r)
        common = sorted(set(b_by) & set(l_by))

        def gap(ts, b_by=b_by, l_by=l_by):
            lv = resistance([r for t in ts for r in l_by[t]])
            bv = resistance([r for t in ts for r in b_by[t]])
            if math.isinf(bv):
                return None
            return lv - bv if math.isfinite(lv) else 1e9

        _, lo, _ = bootstrap(common, _families(by_lang[best] + lrows), gap) if common else (None, None, None)
        if lo is None or lo <= 0:
            tied.append(l)
    return {"best": best, "tied": sorted(tied, key=lambda l: point[l]), "decided": not tied, "resistance": point}


def bootstrap(units: list, families: dict, stat, draws=DRAWS, seed=SEED):
    """Point estimate and interval of stat(units), resampling whole families
    with replacement: units in one family are correlated, so the family is the
    independent sample."""
    groups = defaultdict(list)
    for u in units:
        groups[families[u]].append(u)
    keys = sorted(groups)
    point = stat(units)
    rng = random.Random(seed)
    vals = []
    for _ in range(draws):
        sample = [u for k in rng.choices(keys, k=len(keys)) for u in groups[k]]
        v = stat(sample)
        if v is not None and math.isfinite(v):
            vals.append(v)
    if not vals:
        return point, None, None
    vals.sort()
    a = (1 - LEVEL) / 2
    lo = vals[int(a * (len(vals) - 1))]
    hi = vals[int(math.ceil((1 - a) * (len(vals) - 1)))]
    return point, lo, hi


def verdict(lo, hi, better, worse):
    if lo is None:
        return "no data"
    if lo > 0:
        return better
    if hi < 0:
        return worse
    return "no detectable difference"


def _families(rows):
    fam = {}
    for r in rows:
        if fam.setdefault(r["task"], r["family"]) != r["family"]:
            raise ValueError(f"task {r['task']} has two families: {fam[r['task']]} and {r['family']}")
    return fam


def compare(a_rows, b_rows, a_name="A", b_name="B") -> dict:
    """A minus B, paired by task: score gap and cost-per-pass gap."""
    pa, pb = by_task(a_rows), by_task(b_rows)
    common = sorted(set(pa) & set(pb))
    fam = _families(a_rows + b_rows)
    point, lo, hi = bootstrap(common, fam, lambda ts: sum(pa[t] - pb[t] for t in ts) / len(ts))
    ta, tb = defaultdict(list), defaultdict(list)
    for r in a_rows:
        ta[r["task"]].append(r)
    for r in b_rows:
        tb[r["task"]].append(r)

    def cost_gap(ts):
        ca = cost_per_pass([r for t in ts for r in ta[t]])
        cb = cost_per_pass([r for t in ts for r in tb[t]])
        if ca is None or cb is None or not (math.isfinite(ca) and math.isfinite(cb)):
            return None
        return ca - cb

    c_point, c_lo, c_hi = bootstrap(common, fam, cost_gap)

    def eff_gap(ts):
        ea = _bytes_resistance([r for t in ts for r in ta[t]])
        eb = _bytes_resistance([r for t in ts for r in tb[t]])
        return ea - eb if math.isfinite(ea) and math.isfinite(eb) else None

    e_point, e_lo, e_hi = bootstrap(common, fam, eff_gap)
    return {"a": a_name, "b": b_name, "tasks": len(common), "families": len({fam[t] for t in common}),
            "gap": point, "lo": lo, "hi": hi,
            "verdict": verdict(lo, hi, f"{a_name} is better", f"{b_name} is better"),
            "cost_gap": c_point, "cost_lo": c_lo, "cost_hi": c_hi,
            "eff_gap": e_point, "eff_lo": e_lo, "eff_hi": e_hi,
            "eff_verdict": verdict(e_lo, e_hi, f"{b_name} is more efficient", f"{a_name} is more efficient")}


def compare_versions(new_rows, old_rows, new_name, old_name) -> dict:
    """New minus old on every cell, paired by (task, language). Cells of one
    task family share a resampling unit."""
    pn, po = defaultdict(list), defaultdict(list)
    for r in new_rows:
        pn[(r["task"], r["lang"])].append(r["pass"])
    for r in old_rows:
        po[(r["task"], r["lang"])].append(r["pass"])
    cells = sorted(set(pn) & set(po))
    family_of = _families(new_rows + old_rows)
    fam = {c: family_of[c[0]] for c in cells}

    def gap(cs):
        return sum(_mean(pn[c]) - _mean(po[c]) for c in cs) / len(cs)

    point, lo, hi = bootstrap(cells, fam, gap)
    rn, ro = defaultdict(list), defaultdict(list)
    for r in new_rows:
        rn[(r["task"], r["lang"])].append(r)
    for r in old_rows:
        ro[(r["task"], r["lang"])].append(r)

    def eff_gap(cs):
        en = _bytes_resistance([r for c in cs for r in rn[c]])
        eo = _bytes_resistance([r for c in cs for r in ro[c]])
        return en - eo if math.isfinite(en) and math.isfinite(eo) else None

    e_point, e_lo, e_hi = bootstrap(cells, fam, eff_gap)
    per_lang = {l: compare(select(new_rows, lang=l), select(old_rows, lang=l), new_name, old_name)
                for l in LANGS if select(new_rows, lang=l) and select(old_rows, lang=l)}
    return {"cells": len(cells), "gap": point, "lo": lo, "hi": hi,
            "verdict": verdict(lo, hi, f"{new_name} is better", f"{old_name} is better"),
            "cost_new": cost_per_pass(new_rows), "cost_old": cost_per_pass(old_rows),
            "eff_gap": e_point, "eff_lo": e_lo, "eff_hi": e_hi,
            "eff_verdict": verdict(e_lo, e_hi, f"{old_name} is more efficient", f"{new_name} is more efficient"),
            "per_lang": per_lang}


def nativeness(rows, run, panel_rows, lang) -> dict:
    """The run's score in a language minus the panel's mean score in it,
    paired by task: is this model unusually strong or weak here?"""
    mine = by_task(select(rows, run, lang))
    panel_runs = sorted({r["run"] for r in panel_rows})
    panels = [by_task(select(panel_rows, p, lang)) for p in panel_runs]
    common = sorted(t for t in mine if all(t in p for p in panels))
    if not common or not panels:
        return {"lang": lang, "gap": None, "lo": None, "hi": None, "verdict": "no data"}
    ref = {t: sum(p[t] for p in panels) / len(panels) for t in common}
    point, lo, hi = bootstrap(common, _families(rows + panel_rows),
                              lambda ts: sum(mine[t] - ref[t] for t in ts) / len(ts))
    return {"lang": lang, "gap": point, "lo": lo, "hi": hi,
            "verdict": verdict(lo, hi, "stronger than the panel", "weaker than the panel")}
