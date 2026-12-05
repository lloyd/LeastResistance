import sys

import liftlog


def kg(grams):
    return f"{grams // 1000}.{grams % 1000:03d}"


def chunks(xs, n):
    return [xs[i:i + n] for i in range(0, len(xs), n)]


def read_all(fetch):
    """Every item of a paged list; fetch takes a cursor and returns a page."""
    items, cursor = [], ""
    while True:
        page, cursor = fetch(cursor)
        items += page
        if not cursor:
            return items


def cheer(client, token, me, cheered, name, day):
    try:
        club = client.@@ll_club_find(«token, name»)
    except (liftlog.NotFound, liftlog.Invalid):
        return [f"{name}: no such club"]
    members = read_all(lambda cursor: client.@@ll_club_members(«token, club.id, cursor, 50»))
    others = [m.athlete for m in members if m.athlete != me]
    if len(others) == len(members):
        return [f"{name}: not a member"]
    handles = {}
    for ids in chunks(others, 50):
        handles.update((a.id, a.handle) for a in client.@@ll_athletes_get_many(«token, ids»))
    def fresh_records(athlete):
        """The athlete's records since the day not yet cheered, or None if hidden from you."""
        try:
            records = read_all(lambda cursor: client.@@ll_records_since(«token, athlete, day, cursor, 50»))
        except liftlog.Denied:
            return None
        return [r for r in records if r.id not in cheered]

    todo = [(athlete, fresh_records(athlete)) for athlete in others]
    names = {}
    exercises = sorted({r.exercise for _, records in todo if records for r in records})
    for ids in chunks(exercises, 50):
        names.update((e.id, e.name) for e in client.@@ll_exercises_get_many(«token, ids»))
    out, posted = [], 0
    for athlete, records in todo:
        if records is None:
            out.append(f"{handles[athlete]} private")
            continue
        for r in records:
            what = f"{names[r.exercise]} {kg(r.grams)} x {r.reps}"
            text = f"Nice {names[r.exercise]}: {kg(r.grams)} kg x {r.reps}"
            client.@@ll_comment_post(«token, "record", r.id, text»)
            cheered.add(r.id)
            posted += 1
            out.append(f"{handles[athlete]} {what}")
    out.append(f"{name}: {posted} new")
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
    me = client.@@ll_whoami(«token»)
    mine = read_all(lambda cursor: client.@@ll_comments_by(«token, me, cursor, 50»))
    cheered = {k.target for k in mine if k.kind == "record"}
    out = []
    for line in lines[1:]:
        f = line.split()
        if len(f) == 3 and f[0] == "cheer":
            out += cheer(client, token, me, cheered, f[1], int(f[2]))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
