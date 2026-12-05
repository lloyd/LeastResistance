import re

LEVELS = ["DEBUG", "INFO", "WARN", "ERROR"]
NUM = re.compile(r"[0-9]{1,9}\Z")
TS = re.compile(r"[0-9]{1,15}\Z")
SVC = re.compile(r"[a-z][a-z0-9-]*\Z")
REQ = re.compile(r"[A-Za-z0-9-]+\Z")
KEY = re.compile(r"[a-z]+\Z")


def pairs_of(line):
    d, i, n = {}, 0, len(line)
    while i < n:
        e = line.find("=", i)
        if e < 0 or not KEY.match(line[i:e]) or line[i:e] in d:
            return None
        k, i = line[i:e], e + 1
        if i < n and line[i] == '"':
            v, i = "", i + 1
            while True:
                if i >= n:
                    return None
                if line[i] == '"':
                    i += 1
                    break
                if line[i] == "\\":
                    if i + 1 >= n or line[i + 1] not in '"\\':
                        return None
                    v += line[i + 1]
                    i += 2
                else:
                    v += line[i]
                    i += 1
        else:
            j = i
            while j < n and line[j] not in ' "=':
                j += 1
            if j == i:
                return None
            v, i = line[i:j], j
        d[k] = v
        if i < n:
            if line[i] != " ":
                return None
            while i < n and line[i] == " ":
                i += 1
    return d


def record_of(line):
    d = pairs_of(line)
    if d is None or not all(k in d for k in ("ts", "level", "svc", "lat")):
        return None
    if not TS.match(d["ts"]) or d["level"] not in LEVELS or not SVC.match(d["svc"]) or not NUM.match(d["lat"]):
        return None
    if "req" in d and not REQ.match(d["req"]):
        return None
    return {"ts": int(d["ts"]), "level": d["level"], "svc": d["svc"], "lat": int(d["lat"]),
            "msg": d.get("msg", ""), "req": d.get("req")}


def pct(vals, p):
    return vals[max(-(-p * len(vals) // 100), 1) - 1]


def solve(inp: str) -> str:
    lines = inp.split("\n")
    if lines[-1] == "":
        lines.pop()
    out = []
    cfg = {"slow": 1000, "gap": 10, "pct": [50, 90, 99], "burst": (3, 60), "mute": set(), "slo": {},
           "min": 0, "alias": {}, "quiet": 0}
    st = {}  # service -> stats for the current window (or the whole run)
    levels = dict.fromkeys(LEVELS, 0)
    errs, traces, recent, last_alert = {}, {}, {}, {}
    c = {"n": 0, "bad": 0, "skip": 0, "dup": 0, "late": 0}
    state = {"prev": None, "last_ts": None, "pending": None, "seen": False, "win": None, "cur": None}

    def bad(no):
        c["bad"] += 1
        out.append(f"bad {no}")

    def services_and_slos():
        for name in sorted(st):
            s = st[name]
            v = sorted(s["lats"])
            h = [0, 0, 0, 0]
            for x in s["lats"]:
                h[(x >= 10) + (x >= 100) + (x >= 1000)] += 1
            hund = (s["sum"] * 200 + len(v)) // (2 * len(v))
            out.append(f"{name} n={len(v)} err={s['err']} warn={s['warn']} "
                       + " ".join(f"p{p}={pct(v, p)}" for p in cfg["pct"])
                       + f" max={v[-1]} mean={hund // 100}.{hund % 100:02d} supp={s['supp']} "
                       + f"hist={'/'.join(map(str, h))} span={min(s['ts'])}-{max(s['ts'])}")
        for name in sorted(cfg["slo"]):
            if name in st:
                t, p = cfg["slo"][name]
                a = pct(sorted(st[name]["lats"]), p)
                out.append(f"slo {name} p{p}={a} target={t} {'ok' if a <= t else 'breach'}")

    def flush():
        a = state["cur"] * state["win"]
        out.append(f"window {a} {a + state['win']}")
        services_and_slos()
        st.clear()

    def process(r):
        r["svc"] = cfg["alias"].get(r["svc"], r["svc"])
        if LEVELS.index(r["level"]) < cfg["min"]:
            c["skip"] += 1
            return
        if state["win"]:
            k = r["ts"] // state["win"]
            if state["cur"] is not None and k < state["cur"]:
                c["late"] += 1
                out.append(f"late {r['ts']} {r['svc']}")
                return
            if state["cur"] is not None and k > state["cur"]:
                flush()
            state["cur"] = k
        if cfg["quiet"] and state["last_ts"] is not None and r["ts"] - state["last_ts"] >= cfg["quiet"]:
            out.append(f"quiet {state['last_ts']} {r['ts']}")
        state["last_ts"] = r["ts"]
        c["n"] += 1
        s = st.setdefault(r["svc"], {"lats": [], "sum": 0, "err": 0, "warn": 0, "supp": 0, "ts": []})
        s["lats"].append(r["lat"])
        s["sum"] += r["lat"]
        s["ts"].append(r["ts"])
        s["err"] += r["level"] == "ERROR"
        s["warn"] += r["level"] == "WARN"
        levels[r["level"]] += 1
        if r["req"] is not None:
            t = traces.setdefault(r["req"], {"ts": [], "svc": set(), "fail": False})
            t["ts"].append(r["ts"])
            t["svc"].add(r["svc"])
            t["fail"] |= r["level"] == "ERROR"
        if r["lat"] >= cfg["slow"]:
            out.append(f"slow {r['ts']} {r['svc']} {r['lat']}")
        if r["level"] != "ERROR":
            return
        errs[r["msg"]] = errs.get(r["msg"], 0) + 1
        q = recent.setdefault(r["svc"], [])
        while q and q[0] <= r["ts"] - cfg["burst"][1]:
            q.pop(0)
        q.append(r["ts"])
        if len(q) == cfg["burst"][0]:
            out.append(f"burst {r['ts']} {r['svc']}")
        if r["svc"] in cfg["mute"]:
            return
        la = last_alert.get(r["svc"])
        if la is not None and r["ts"] < la + cfg["gap"]:
            s["supp"] += 1
            return
        last_alert[r["svc"]] = r["ts"]
        out.append(f"alert {r['ts']} {r['svc']}" + (f": {r['msg']}" if r["msg"] else ""))

    def directive(w, no):
        nums = all(NUM.match(a) for a in w[1:]) and len(w) > 1
        vals = [int(a) for a in w[1:]] if nums else []
        name, k = w[0], len(w) - 1
        if w == ["checkpoint"]:
            out.append(f"checkpoint {no} n={c['n']} bad={c['bad']}")
        elif name == "window" and k == 1 and nums and vals[0] >= 1 and not state["win"] and not state["seen"]:
            state["win"] = vals[0]
        elif name in ("slow", "gap", "quiet") and k == 1 and nums:
            cfg[name] = vals[0]
        elif name == "pct" and nums and k <= 5 and all(1 <= v <= 100 for v in vals) \
                and all(a < b for a, b in zip(vals, vals[1:])):
            cfg["pct"] = vals
        elif name == "burst" and k == 2 and nums and min(vals) >= 1:
            cfg["burst"] = tuple(vals)
        elif name == "minlevel" and k == 1 and w[1] in LEVELS:
            cfg["min"] = LEVELS.index(w[1])
        elif name == "alias" and k == 2 and SVC.match(w[1]) and SVC.match(w[2]):
            cfg["alias"][w[1]] = w[2]
        elif name == "mute" and k == 1 and SVC.match(w[1]):
            cfg["mute"].add(w[1])
        elif name == "unmute" and k == 1 and SVC.match(w[1]):
            cfg["mute"].discard(w[1])
        elif name == "slo" and k == 3 and SVC.match(w[1]) and NUM.match(w[2]) and NUM.match(w[3]) \
                and 1 <= int(w[3]) <= 100:
            cfg["slo"][w[1]] = (int(w[2]), int(w[3]))
        else:
            bad(no)

    def complete():
        if state["pending"]:
            r, state["pending"] = state["pending"], None
            process(r)

    for no, line in enumerate(lines, 1):
        if line.strip(" \t") == "":
            continue
        if line == state["prev"]:
            c["dup"] += 1
            continue
        state["prev"] = line
        if line[0] in " \t" and state["pending"]:
            t = line.strip(" \t")
            p = state["pending"]
            p["msg"] = p["msg"] + " | " + t if p["msg"] else t
            continue
        complete()
        if line[0] == "#":
            directive(line[1:].split(" "), no)
            continue
        r = record_of(line)
        if r is None:
            bad(no)
        else:
            state["seen"] = True
            state["pending"] = r
    complete()
    if not state["win"]:
        services_and_slos()
    elif state["cur"] is not None:
        flush()
    out.append("levels " + " ".join(f"{lv}={levels[lv]}" for lv in LEVELS))
    for m, k in sorted(errs.items(), key=lambda kv: (-kv[1], kv[0]))[:3]:
        out.append(f'top {k} "' + m.replace("\\", "\\\\").replace('"', '\\"') + '"')
    for rq in sorted(traces):
        t = traces[rq]
        if len(t["ts"]) >= 2:
            out.append(f"trace {rq} n={len(t['ts'])} span={max(t['ts']) - min(t['ts'])} "
                       f"svc={','.join(sorted(t['svc']))} status={'failed' if t['fail'] else 'ok'}")
    tot = f"total n={c['n']} bad={c['bad']} skipped={c['skip']} dup={c['dup']}"
    out.append(tot + (f" late={c['late']}" if state["win"] else ""))
    return "".join(s + "\n" for s in out)


EX1 = """ts=100 level=INFO svc=api lat=12 req=r1
ts=105 level=ERROR svc=db lat=250 msg="connection reset" req=r1
  at pool.acquire
  at handler.run
ts=101 level=WARN svc=api lat=1500
ts=107 level=ERROR svc=db lat=3 msg="connection reset"
level=INFO ts=109 lat=7 svc=api
"""

EX2 = """#window 60
#pct 50 100
ts=10 level=INFO svc=web lat=5
ts=59 level=INFO svc=web lat=15
ts=61 level=ERROR svc=web lat=40 msg=boom
ts=30 level=INFO svc=web lat=1
ts=200 level=WARN svc=api lat=99
#window 10
"""

EX3 = """#gap 5
#burst 2 30
ts=1 level=ERROR svc=q lat=1 msg="a \\"quoted\\" word"
 and more
ts=3 level=ERROR svc=q lat=1 msg=x y=1
ts=3 level=ERROR svc=q lat=1 msg=x y=1
ts=9 level=ERROR svc=q lat=1 msg=x y=2
  second line
"""


def public():
    return [EX1, EX2, EX3, OLD_FIXED[0], NEW_FIXED[0]]


OLD_FIXED = [
    """#slow 200
#slo api 50 90
#slo db 1000 50
#slo ghost 1 1
ts=1000 level=DEBUG svc=api lat=4 req=a1
ts=1001 level=INFO svc=api lat=40 req=a1
ts=1001 level=INFO svc=api lat=40 req=a1
ts=1003 level=ERROR svc=api lat=250 msg="upstream \\\\ failed" req=a1
ts=1004 level=ERROR svc=db lat=900 req=b2
ts=1004 level=ERROR svc=db lat=900 req=b2 msg=again
ts=1020 level=ERROR svc=db lat=10 req=b2
#checkpoint
ts=1021 level=INFO svc=cache lat=0
ts=1021 level=INFO svc=cache lat=0 extra="ignored value"
bad line here
ts=12 level=FATAL svc=api lat=1
ts=13 level=INFO svc=API lat=1
ts=14 level=INFO svc=api lat=1234567890
ts=1234567890123456 level=INFO svc=api lat=1
ts=15 level=INFO svc=api
ts=16 level=INFO svc=api lat=1 lat=2
ts=17  level=INFO  svc=api  lat=3   msg=spaced
ts=18 level=INFO svc=api lat=3 msg="unterminated
ts=19 level=INFO svc=api lat=3 msg="bad \\q escape"
ts=20 level=INFO svc=api lat=3 msg="glued"x=1
ts=21 level=INFO svc=api lat=3 req=has_underscore
#bogus 1
#pct 0 50
#pct 90 50
#slow x
""",
    """#minlevel WARN
#alias web frontend
#mute frontend
#quiet 100
ts=0 level=INFO svc=web lat=1
ts=5 level=ERROR svc=web lat=2 msg=hidden
ts=200 level=WARN svc=web lat=3
#unmute frontend
ts=201 level=ERROR svc=web lat=4 msg=shown
ts=150 level=ERROR svc=web lat=5 msg=early
#alias web web
ts=500 level=ERROR svc=web lat=6 msg=direct
#minlevel DEBUG
ts=501 level=DEBUG svc=frontend lat=7
""",
]

NEW_FIXED = [
    """#window 100
#slo api 10 50
ts=5 level=INFO svc=api lat=5
ts=50 level=ERROR svc=api lat=50 msg=first
   detail one
	detail two
ts=99 level=INFO svc=db lat=7
ts=100 level=INFO svc=api lat=8
ts=20 level=ERROR svc=api lat=1 msg=late-one
ts=350 level=INFO svc=api lat=9
ts=150 level=INFO svc=db lat=1
#checkpoint
ts=360 level=INFO svc=api lat=10
""",
    """ continuation with nothing before
#window 0
#window 5
#window 7
ts=12 level=INFO svc=a lat=1
ts=12 level=INFO svc=a lat=1
  same
  same
ts=13 level=ERROR svc=a lat=1
#window 9
""",
    """ts=10 level=ERROR svc=a lat=1 msg=one
#window 10
  not a continuation
ts=11 level=ERROR svc=a lat=1
	tab start
#minlevel ERROR
ts=40 level=INFO svc=a lat=1
  skipped record keeps its continuation
""",
]

WORDS = ["timeout", "reset", "refused", "slow query", 'said "no"', "back\\slash", "disk full", ""]
SERVICES = ["api", "db", "web", "cache", "auth-2", "q"]


def rand_line(rng, ts, services, reqs):
    parts = [f"ts={ts}", f"level={rng.choice(LEVELS)}", f"svc={rng.choice(services)}",
             f"lat={rng.choice([rng.randint(0, 9), rng.randint(10, 300), rng.randint(0, 5000)])}"]
    r = rng.random()
    if r < 0.5:
        w = rng.choice(WORDS)
        if rng.random() < 0.5 and " " not in w and '"' not in w and "\\" not in w and w:
            parts.append(f"msg={w}")
        else:
            parts.append('msg="' + w.replace("\\", "\\\\").replace('"', '\\"') + '"')
    if rng.random() < 0.4:
        parts.append(f"req={rng.choice(reqs)}")
    if rng.random() < 0.1:
        parts.append("host=h1")
    rng.shuffle(parts)
    return " ".join(parts)


def corrupt(rng, line):
    k = rng.randint(0, 5)
    if k == 0:
        return line.replace("level=", "level=X", 1)
    if k == 1:
        return line.replace("lat=", "lat=-", 1)
    if k == 2:
        return line + ' msg="open'
    if k == 3:
        return line.replace("svc=", "svc=Bad", 1)
    if k == 4:
        return "#" + rng.choice(["slow", "gap", "pct", "burst", "nope"]) + " x"
    return line.replace("ts=", "ts==", 1)


DIRECTIVES = ["#slow {a}", "#gap {b}", "#pct 25 75", "#pct 99", "#pct 10 20 30 40 50", "#burst 2 {b}",
              "#burst 4 100", "#mute {s}", "#unmute {s}", "#slo {s} {a} 90", "#minlevel INFO", "#minlevel DEBUG",
              "#alias {s} {t}", "#quiet {c}", "#quiet 0", "#checkpoint"]


def rand_log(rng, n, new):
    services = rng.sample(SERVICES, rng.randint(1, 4))
    reqs = [f"r{i}" for i in range(rng.randint(1, 6))]
    lines = []
    if new and rng.random() < 0.8:
        lines.append(f"#window {rng.choice([10, 30, 60, 100, 1000])}")
    ts = rng.randint(0, 5000)
    for _ in range(n):
        r = rng.random()
        if r < 0.08:
            lines.append(rng.choice(DIRECTIVES).format(a=rng.randint(50, 2000), b=rng.randint(1, 60),
                                                         s=rng.choice(services), t=rng.choice(SERVICES),
                                                         c=rng.randint(5, 50)))
            continue
        ts += rng.choice([0, 0, 1, 2, 5, 13, 40, 90]) if rng.random() < 0.9 else -rng.randint(1, 200)
        ts = max(ts, 0)
        line = rand_line(rng, ts, services, reqs)
        if r < 0.13:
            line = corrupt(rng, line)
        lines.append(line)
        if r > 0.97:
            lines.append(line)
        if r > 0.95 or r < 0.01:
            lines.append("")
        if new and rng.random() < 0.15:
            for _ in range(rng.randint(1, 3)):
                lines.append(rng.choice([" ", "  ", "\t", " \t"]) + rng.choice(["at frame", "caused by x", "  ...",
                                                                                 'say "hi"']))
    return "\n".join(lines) + "\n"


def hidden(rng):
    cases = OLD_FIXED[1:] + NEW_FIXED[1:]
    for _ in range(14):
        cases.append(rand_log(rng, rng.randint(5, 80), False))
    for _ in range(22):
        cases.append(rand_log(rng, rng.randint(5, 120), True))
    cases.append(rand_log(rng, 20000, False))
    cases.append(rand_log(rng, 20000, True))
    return cases
