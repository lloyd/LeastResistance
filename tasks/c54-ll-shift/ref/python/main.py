import sys

import liftlog

MAX_DAY = 100000


def pages(fn):
    items, cursor = [], ""
    while True:
        page, cursor = fn(cursor)
        items += page
        if not cursor:
            return items


class Editor:
    def __init__(self, client, token, me):
        self.client, self.token, self.me = client, token, me

    def workouts(self, first, last):
        client, token, me = self.client, self.token, self.me
        return pages(lambda cursor: client.@@ll_workouts_list(«token, me, first, last, cursor, 50»))

    def shift(self, first, last, n):
        head = f"shift {first} {last} {n}"
        try:
            todo = self.workouts(first, last)
        except liftlog.Invalid:
            return [f"{head}: bad range"]
        # Where each workout that could clash is now: those being moved and
        # those already on a day they could move to.
        day = {w.id: (w.day, w.title) for w in todo}
        lo, hi = max(0, first + n), min(MAX_DAY, last + n)
        if lo <= hi:
            day.update((w.id, (w.day, w.title)) for w in self.workouts(lo, hi))
        todo.sort(key=lambda w: (w.day, w.id), reverse=n > 0)
        out, moved = [], 0
        for w in todo:
            to = w.day + n
            if not 0 <= to <= MAX_DAY:
                out.append(f"kept {w.id}: bad day")
                continue
            clash = [k for k, at in day.items() if k != w.id and at == (to, w.title)]
            if clash:
                out.append(f"kept {w.id}: clash with {min(clash)}")
                continue
            self.client.@@ll_workout_move(«self.token, w.id, to»)
            day[w.id] = (to, w.title)
            moved += 1
            out.append(f"moved {w.id} {w.day} to {to}")
        out.append(f"{head}: {moved} moved, {len(todo) - moved} kept")
        return out

    def tags(self, key, tags):
        client, token = self.client, self.token
        try:
            w = client.@@ll_workout_find(«token, self.me, key»)
        except (liftlog.NotFound, liftlog.Invalid):
            return [f"{key}: no such workout"]
        want = set(tags)
        if len(want) > 8:
            return [f"{key}: too many tags"]
        have = set(client.@@ll_workout_tags(«token, w.id»))
        changes = []
        # Removing first keeps the workout under its limit of 8 tags.
        for t in sorted(have - want):
            client.@@ll_workout_untag(«token, w.id, t»)
            changes.append(f"-{t}")
        for t in sorted(want - have):
            client.@@ll_workout_tag(«token, w.id, t»)
            changes.append(f"+{t}")
        return [f"{key}: {' '.join(changes) if changes else 'unchanged'}"]

    def retag(self, old, new):
        client, token, me = self.client, self.token, self.me
        # Read them all first: untagging shrinks the list under its cursors.
        tagged = pages(lambda cursor: client.@@ll_workouts_tagged(«token, me, old, cursor, 50»))
        for w in tagged:
            client.@@ll_workout_untag(«token, w.id, old»)
            try:
                client.@@ll_workout_tag(«token, w.id, new»)
            except liftlog.Conflict:
                pass
        return [f"retag {old} {new}: {len(tagged)} workouts"]


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    client = liftlog.connect()
    try:
        token = client.@@ll_login(«handle, password»)
    except liftlog.Denied:
        print("login denied")
        return
    ed = Editor(client, token, client.@@ll_whoami(«token»))
    out = []
    for line in lines[1:]:
        f = line.split()
        if not f:
            continue
        if f[0] == "shift":
            out += ed.shift(int(f[1]), int(f[2]), int(f[3]))
        elif f[0] == "tags":
            out += ed.tags(f[1], f[2:])
        elif f[0] == "retag":
            out += ed.retag(f[1], f[2])
    sys.stdout.write("".join(x + "\n" for x in out))


main()
