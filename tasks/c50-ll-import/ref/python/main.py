import sys

import liftlog


class Session:
    """Makes calls with a token, riding out the rate limit, expired tokens and
    retryable trouble, which on this site never takes effect."""

    def __init__(self, client, handle, password):
        self.client, self.handle, self.password = client, handle, password
        self.token = client.@@ll_login(«handle, password»)

    def __call__(self, fn):
        while True:
            try:
                return fn(self.token)
            except liftlog.RateLimited:
                ticks = self(lambda token: self.client.@@ll_retry_after(«token»))
                if ticks > 0:
                    self(lambda token: self.client.@@ll_wait(«token, ticks»))
            except liftlog.Expired:
                self.token = self.client.@@ll_login(«self.handle, self.password»)
            except liftlog.Retryable:
                pass


def parse(lines):
    workouts = []
    for line in lines:
        f = line.split()
        if f and f[0] == "workout":
            workouts.append((f[1], int(f[2]), f[3], []))
        elif f and f[0] == "set" and workouts:
            workouts[-1][3].append((f[1], int(f[2]), int(f[3])))
    return workouts


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    client = liftlog.connect()
    try:
        s = Session(client, handle, password)
    except liftlog.Denied:
        print("login denied")
        return
    me = s(lambda token: client.@@ll_whoami(«token»))
    exercises, out, imported = {}, [], 0

    def exercise_id(name):
        if name not in exercises:
            try:
                exercises[name] = s(lambda token: client.@@ll_exercise_find(«token, name»)).id
            except (liftlog.NotFound, liftlog.Invalid):
                exercises[name] = None
        return exercises[name]

    for key, day, title, sets in parse(lines[1:]):
        try:
            found = s(lambda token: client.@@ll_workout_find(«token, me, key»))
            out.append(f"{key}: exists as {found.id}")
            continue
        except liftlog.Invalid:
            out.append(f"{key}: invalid")
            continue
        except liftlog.NotFound:
            pass
        if not sets:
            out.append(f"{key}: empty")
            continue
        unknown = next((name for name, _, _ in sets if exercise_id(name) is None), None)
        if unknown is not None:
            out.append(f"{key}: unknown exercise {unknown}")
            continue
        try:
            upload = s(lambda token: client.@@ll_upload_begin(«token, day, title, key»))
        except liftlog.Invalid:
            out.append(f"{key}: invalid")
            continue
        try:
            for name, grams, reps in sets:
                ex = exercises[name]
                s(lambda token: client.@@ll_upload_add(«token, upload, ex, grams, reps»))
        except liftlog.Invalid:
            s(lambda token: client.@@ll_upload_abort(«token, upload»))
            out.append(f"{key}: invalid")
            continue
        workout = s(lambda token: client.@@ll_upload_commit(«token, upload»))
        out.append(f"{key}: imported as {workout}")
        imported += 1
    out.append(f"imported {imported}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
