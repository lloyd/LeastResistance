import sys

import liftlog


def kg(grams):
    return f"{grams // 1000}.{grams % 1000:03d}"


def chunks(xs, n):
    return [xs[i:i + n] for i in range(0, len(xs), n)]


def best(client, token, handle, first, last):
    head = f"{handle} {first}-{last}:"
    try:
        athlete = client.@@ll_athlete_find(«token, handle»)
    except (liftlog.NotFound, liftlog.Invalid):
        return [f"{head} unknown"]
    workouts, cursor = [], ""
    try:
        while True:
            page, cursor = client.@@ll_workouts_list(«token, athlete.id, first, last, cursor, 50»)
            workouts += page
            if not cursor:
                break
    except liftlog.Invalid:
        return [f"{head} bad range"]
    except liftlog.Denied:
        return [f"{head} private"]
    sets = []
    for ids in chunks([w.id for w in workouts if w.sets > 0], 20):
        sets += client.@@ll_sets_for_workouts(«token, ids»)
    names = {}
    for ids in chunks(sorted({s.exercise for s in sets}), 50):
        names.update((e.id, e.name) for e in client.@@ll_exercises_get_many(«token, ids»))
    top, count = {}, {}
    for s in sets:
        top[s.exercise] = max(top.get(s.exercise, (0, 0)), (s.grams, s.reps))
        count[s.exercise] = count.get(s.exercise, 0) + 1
    volume = sum(s.grams * s.reps for s in sets)
    out = [f"{head} {len(workouts)} workouts, {len(sets)} sets, {kg(volume)} kg"]
    for e in sorted(top, key=lambda e: names[e]):
        grams, reps = top[e]
        out.append(f"- {names[e]} {kg(grams)} x {reps}, {count[e]} sets")
    return out


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    client = liftlog.connect()
    try:
        token = client.@@ll_login(«handle, password»)
    except liftlog.Denied:
        print("login denied")
        return
    out = []
    for line in lines[1:]:
        f = line.split()
        if len(f) == 4 and f[0] == "best":
            out += best(client, token, f[1], int(f[2]), int(f[3]))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
