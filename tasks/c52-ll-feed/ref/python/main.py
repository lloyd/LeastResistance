import sys

import liftlog


def kg(grams):
    return f"{grams // 1000}.{grams % 1000:03d}"


def chunks(xs, n):
    return [xs[i:i + n] for i in range(0, len(xs), n)]


def digest(client, token, day):
    workouts, cursor = [], ""
    while True:
        page, cursor = client.@@ll_feed(«token, cursor, 50»)
        workouts += [w for w in page if w.day >= day]
        # The feed runs latest first, so nothing after this page is recent enough.
        if not cursor or page[-1].day < day:
            break
    sets = []
    for ids in chunks([w.id for w in workouts if w.sets > 0], 20):
        sets += client.@@ll_sets_for_workouts(«token, ids»)
    handles, names = {}, {}
    for ids in chunks(sorted({w.athlete for w in workouts}), 50):
        handles.update((a.id, a.handle) for a in client.@@ll_athletes_get_many(«token, ids»))
    for ids in chunks(sorted({s.exercise for s in sets}), 50):
        names.update((e.id, e.name) for e in client.@@ll_exercises_get_many(«token, ids»))
    owner = {w.id: w.athlete for w in workouts}
    count, nsets, volume, top = {}, {}, {}, {}
    for w in workouts:
        count[w.athlete] = count.get(w.athlete, 0) + 1
    for s in sets:
        a = owner[s.workout]
        nsets[a] = nsets.get(a, 0) + 1
        volume[a] = volume.get(a, 0) + s.grams * s.reps
        if a not in top or (s.grams, s.reps, -s.id) > (top[a].grams, top[a].reps, -top[a].id):
            top[a] = s
    out = [f"digest {day}: {len(workouts)} workouts from {len(count)} athletes"]
    for a in sorted(count, key=lambda a: (-volume.get(a, 0), handles[a])):
        line = f"{handles[a]} {count[a]} workouts, {nsets.get(a, 0)} sets, {kg(volume.get(a, 0))} kg"
        if a in top:
            s = top[a]
            line += f", best {names[s.exercise]} {kg(s.grams)} x {s.reps}"
        out.append(line)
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
        if len(f) == 2 and f[0] == "digest":
            out += digest(client, token, int(f[1]))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
