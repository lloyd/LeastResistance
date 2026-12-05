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
                self.pause()
            except liftlog.Expired:
                self.token = self.client.@@ll_login(«self.handle, self.password»)
            except liftlog.Retryable:
                pass

    def pause(self):
        ticks = self(lambda token: self.client.@@ll_retry_after(«token»))
        if ticks > 0:
            self(lambda token: self.client.@@ll_wait(«token, ticks»))


def parse(lines):
    workouts = []
    for line in lines:
        f = line.split()
        if f and f[0] == "workout":
            workouts.append((f[1], int(f[2]), f[3], []))
        elif f and f[0] == "set" and workouts:
            workouts[-1][3].append((f[1], int(f[2]), int(f[3])))
    return workouts


class Importer:
    def __init__(self, client, s):
        self.client, self.s = client, s
        self.me = s(lambda token: client.@@ll_whoami(«token»))
        self.exercises = {}

    def exercise_id(self, name):
        if name not in self.exercises:
            try:
                self.exercises[name] = self.s(lambda token: self.client.@@ll_exercise_find(«token, name»)).id
            except (liftlog.NotFound, liftlog.Invalid):
                self.exercises[name] = None
        return self.exercises[name]

    def add(self, upload, exercise, grams, reps):
        self.s(lambda token: self.client.@@ll_upload_add(«token, upload, exercise, grams, reps»))

    def run(self, key, day, title, sets):
        """Imports one workout; returns the line to print and whether it was imported."""
        client, s, me = self.client, self.s, self.me
        try:
            found = s(lambda token: client.@@ll_workout_find(«token, me, key»))
            return f"{key}: exists as {found.id}", False
        except liftlog.Invalid:
            return f"{key}: invalid", False
        except liftlog.NotFound:
            pass
        if not sets:
            return f"{key}: empty", False
        unknown = next((name for name, _, _ in sets if self.exercise_id(name) is None), None)
        if unknown is not None:
            return f"{key}: unknown exercise {unknown}", False
        try:
            upload = s(lambda token: client.@@ll_upload_begin(«token, day, title, key»))
        except liftlog.Invalid:
            return f"{key}: invalid", False
        try:
            for name, grams, reps in sets:
                self.add(upload, self.exercises[name], grams, reps)
        except liftlog.Invalid:
            s(lambda token: client.@@ll_upload_abort(«token, upload»))
            return f"{key}: invalid", False
        workout = s(lambda token: client.@@ll_upload_commit(«token, upload»))
        return f"{key}: imported as {workout}", True


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    client = liftlog.connect()
    try:
        s = Session(client, handle, password)
    except liftlog.Denied:
        print("login denied")
        return
    im = Importer(client, s)
    out, imported = [], 0
    for workout in parse(lines[1:]):
        line, done = im.run(*workout)
        out.append(line)
        imported += done
    out.append(f"imported {imported}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
