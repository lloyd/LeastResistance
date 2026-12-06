import json
import math
import sys
from pathlib import Path

from . import analysis as A
from .langs import LANGS
from .tasks import OUT_DIR, seed_key, PUBLIC_SEED


def caveats(mine) -> list[str]:
    """What makes a run unofficial or hard to reproduce, one line each."""
    out = []
    if any(r.get("seed_key") == seed_key(PUBLIC_SEED) for r in mine):
        out.append("Hidden tests came from the public seed: anyone can regenerate them. Unofficial.")
    commits = sorted({r.get("commit") or "unrecorded" for r in mine})
    if len(commits) > 1:
        out.append(f"Rows ran on {len(commits)} harness commits: {', '.join(commits)}.")
    if any(str(r.get("commit", "")).endswith("-dirty") for r in mine):
        out.append("Some rows ran from a tree with uncommitted changes.")
    return out


def _f(x, fmt="{:.2f}"):
    if x is None:
        return "–"
    if isinstance(x, float) and math.isinf(x):
        return "∞"
    return fmt.format(x)


def _pct(x):
    return _f(x if x is None else 100 * x, "{:.0f}%")


def _gap(c, money=False):
    if c.get("gap") is None:
        return "no data"
    if money:
        return f"{_f(c['cost_gap'], '{:+.4f}')} USD [{_f(c['cost_lo'], '{:+.4f}')}, {_f(c['cost_hi'], '{:+.4f}')}]"
    return f"{100 * c['gap']:+.1f} pts [{_f(c['lo'] * 100 if c['lo'] is not None else None, '{:+.1f}')}, " \
           f"{_f(c['hi'] * 100 if c['hi'] is not None else None, '{:+.1f}')}]"


def _ival(lo, hi) -> str:
    if lo is None:
        return "[no interval]"
    return f"[{100 * lo:.1f}, {100 * hi:.1f}]"


def headline_lines(rows) -> list[str]:
    """The score first: one number for the run, then each language and the
    spread from the best to the worst."""
    h = A.headline(rows)
    if h["score"] is None:
        return ["No scored trials."]
    if h["tiers"] == ["A"]:
        how = "tier A only, a smoke test: not a benchmark score"
    elif len(h["tiers"]) == 1:
        how = f"tier {h['tiers'][0]} only, tier A (a smoke test) left out"
    else:
        how = f"tiers {', '.join(h['tiers'])} weigh the same, tier A (a smoke test) left out"
    out = [f"**Score: {100 * h['score']:.1f}%** {_ival(h['lo'], h['hi'])}, over {h['tasks']} tasks; {how}."]
    e = A.efficiency(rows)
    if e["bytes"] is not None:
        ival = "[no interval]" if e["lo"] is None else f"[{e['lo']:.2f}, {e['hi']:.2f}]"
        cost = "" if e["cost_per_pass"] is None else f"; cost per pass {_f(e['cost_per_pass'], '{:.4f}')} USD"
        out += ["", f"**Efficiency: {e['bytes']:.2f}** output tokens per reference byte of passed work {ival}, "
                    f"resistance {_f(e['resistance'])}x{cost}. Lower is better; it separates models that pass "
                    "the same tasks."]
    out += [""]
    ls = A.language_scores(rows)
    ranked = sorted(ls["languages"].items(), key=lambda kv: -(kv[1]["score"] or 0))
    out += ["| Language | Score | 95% interval |", "|---|---|---|"]
    out += [f"| {LANGS[l].display} | {_pct(v['score'])} | {_ival(v['lo'], v['hi'])} |" for l, v in ranked]
    sp = ls["spread"]
    if sp["gap"] is not None:
        verdict = A.verdict(sp["lo"], sp["hi"], "a real gap", "a real gap")
        out += ["", f"Spread: {LANGS[sp['best']].display} minus {LANGS[sp['worst']].display} is "
                    f"{100 * sp['gap']:+.1f} pts {_ival(sp['lo'], sp['hi'])}: {verdict}."]
    return out


def plr_line(plr) -> str:
    if not plr["best"]:
        return "No language had a passing trial."
    best = f"**{LANGS[plr['best']].display}**, at {_f(plr['resistance'][plr['best']])}x the reference minimum"
    if plr["decided"]:
        return best + f", ahead of every other language at {A.LEVEL:.0%}."
    others = ", ".join(f"{LANGS[l].display} ({_f(plr['resistance'][l])}x)" for l in plr["tied"])
    return (best + f". Not decided: at {A.LEVEL:.0%} it cannot be told apart from {others}, "
            "so there is no single path of least resistance yet.")


def scores_table(sc: dict) -> list[str]:
    tiers = sorted({t for s in sc.values() for t in s["tiers"]})
    head = ["Language", "Score", *[f"Tier {t}" for t in tiers], "First build", "Calls to green", "Lint clean",
            "Resistance", "Resistance (bytes)", "Bloat", "Cost/pass USD", "Model s", "Tok/s", "Tool time"]
    lines = ["| " + " | ".join(head) + " |", "|" + "---|" * len(head)]
    for lang, s in sc.items():
        cells = [LANGS[lang].display, _pct(s["score"]), *[_pct(s["tiers"].get(t)) for t in tiers],
                 _pct(s["first_build"]), _f(s["calls_to_green"], "{:.1f}"), _pct(s["lint_clean"]),
                 _f(s["resistance"]), _f(s["bytes_resistance"]), _f(s["bloat"]), _f(s["cost_per_pass"], "{:.4f}"),
                 _f(s["model_seconds"], "{:.1f}"), _f(s["tokens_per_second"], "{:.0f}"), _f(s["tool_time"])]
        lines.append("| " + " | ".join(cells) + " |")
    return lines


def _eff(c) -> str:
    if c.get("eff_gap") is None:
        return "no data"
    return f"{c['eff_gap']:+.2f} [{_f(c['eff_lo'], '{:+.2f}')}, {_f(c['eff_hi'], '{:+.2f}')}], {c['eff_verdict']}"


def compare_lines(title, c) -> list[str]:
    return [f"**{title}:** {c['verdict']}. Gap {_gap(c)}, over {c['tasks']} tasks in {c['families']} families. "
            f"Output tokens per reference byte, A minus B: {_eff(c)}. "
            f"Cost per passed task, A minus B: {_gap(c, money=True)}.", ""]


def audit_lines(rows) -> list[str]:
    found = A.identical_failures(rows)
    if not found:
        return []
    out = ["## Specs to audit", "",
           "These tasks failed on the same number of hidden cases in three or more languages: a reading the "
           "oracle rejects. Check the spec before calling it the model's mistake.", ""]
    out += [f"- `{d['task']}`: {d['passed']}/{d['total']} in {len(d['langs'])} languages "
            f"({', '.join(LANGS[l].display for l in d['langs'])})" for d in found]
    return out + [""]


def report(rows, run, panel=None, base=None, previous=None, dropped=0) -> str:
    mine = A.select(rows, run)
    if not mine:
        raise SystemExit(f"no rows for run {run!r}")
    sc = A.scores(rows, run)
    out = [f"# LeastResistance report: {run}", "",
           f"Model `{mine[0]['model']}` ({mine[0]['provider']}), effort {mine[0]['effort']}, "
           f"backend {mine[0]['backend']}. {len(mine)} trials. Intervals are {A.LEVEL:.0%} bootstrap intervals "
           f"over task families; a verdict names a winner only when its interval excludes zero.", ""]
    if dropped:
        out += [f"> {dropped} trials ended in a harness error (a missing tool or a dead container) and are "
                "left out. Rerun them: they say nothing about the model.", ""]
    if any(r["backend"] != "docker" for r in mine):
        out += ["> These rows ran on the local backend: no isolation or pinned toolchains. "
                "They are not benchmark results.", ""]
    if any(r["provider"] == "reference" for r in mine):
        out += ["> These rows come from the scripted reference agent, not a model.", ""]
    for c in caveats(mine):
        out += [f"> {c}", ""]
    out += ["## Score", ""] + headline_lines(mine) + [""]
    plr = A.path_of_least_resistance(rows, run)
    out += ["## Path of least resistance", "", plr_line(plr), "", "## Details by language", "",
            "Lint clean compares a language with itself across models, never two languages: each has its own "
            "linter and rules.", ""]
    out += scores_table(sc) + [""]
    out += audit_lines(mine)
    out += ["## Questions", ""]
    for a, b in (("go", "rust"), ("javascript", "lua")):
        if a in sc and b in sc:
            c = A.compare(A.select(rows, run, a), A.select(rows, run, b), LANGS[a].display, LANGS[b].display)
            out += compare_lines(f"{LANGS[a].display} or {LANGS[b].display}", c)
    if base:
        out += [f"### Against base `{base}`", ""]
        if A.select(rows, run, "lua") and A.select(rows, base, "lua"):
            out += compare_lines("Lua gain (this run on Lua minus base on Lua)",
                                 A.compare(A.select(rows, run, "lua"), A.select(rows, base, "lua"), run, base))
        if A.select(rows, run, "lua") and A.select(rows, base, "javascript"):
            out += compare_lines("Tuned Lua vs untuned JavaScript",
                                 A.compare(A.select(rows, run, "lua"), A.select(rows, base, "javascript"),
                                           f"{run} Lua", f"{base} JavaScript"))
        for lang in LANGS:
            if lang != "lua" and A.select(rows, run, lang) and A.select(rows, base, lang):
                c = A.compare(A.select(rows, run, lang), A.select(rows, base, lang), run, base)
                out += [f"- {LANGS[lang].display}: {c['verdict']}, {_gap(c)}"]
        out += [""]
    if previous:
        v = A.compare_versions(mine, A.select(rows, previous), run, previous)
        out += [f"### Against previous version `{previous}`", "",
                f"**Overall:** {v['verdict']}. Gap {_gap(v)} over {v['cells']} cells. "
                f"Output tokens per reference byte, new minus old: {_eff(v)}. "
                f"Cost per passed task: {_f(v['cost_new'], '{:.4f}')} USD, was {_f(v['cost_old'], '{:.4f}')}.", ""]
        for lang, c in v["per_lang"].items():
            out += [f"- {LANGS[lang].display}: {c['verdict']}, {_gap(c)}"]
        out += [""]
    if panel:
        prow = [r for r in rows if r["run"] in panel]
        out += [f"### Nativeness against the panel ({', '.join(panel)})", ""]
        for lang in sc:
            n = A.nativeness(rows, run, prow, lang)
            out += [f"- {LANGS[lang].display}: {n['verdict']}, {_gap(n)}"]
        out += [""]
    out += ["---", "", "Generated by `python3 -m lr report`. Do not edit by hand.", ""]
    return "\n".join(out)


def print_scores(rows, runs, dropped=0):
    for run in runs:
        sc = A.scores(rows, run)
        print(f"\n{run}")
        print("\n".join(headline_lines(A.select(rows, run))).replace("**", ""))
        print("\nPath of least resistance: " + plr_line(A.path_of_least_resistance(rows, run)).replace("**", ""))
        print("\n".join(scores_table(sc)))
        for line in audit_lines(A.select(rows, run)):
            if line.startswith("- "):
                print("Audit spec:" + line[1:])
        for c in caveats(A.select(rows, run)):
            print(f"Note: {c}")
    if dropped:
        print(f"\n{dropped} rows with harness errors were left out; they say nothing about the model.")


def main_compare(rows, a: str, b: str, versions=False):
    if versions:
        v = A.compare_versions(A.select(rows, b), A.select(rows, a), b, a)
        json.dump(v, sys.stdout, indent=1, default=str)
        print()
        return
    (ra, la), (rb, lb) = (x.split(":") for x in (a, b))
    c = A.compare(A.select(rows, ra, la), A.select(rows, rb, lb), a, b)
    print("\n".join(compare_lines(f"{a} vs {b}", c)))


def write_report(rows, run, **kw) -> Path:
    path = OUT_DIR / "reports" / f"{run}.md"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(report(rows, run, **kw))
    return path
