import sys

import liftlog

ATTEMPTS = 3


class Session:
    """Makes calls with a token, riding out the rate limit and expired tokens."""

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


class Broken(Exception):
    """The upload failed for good and must be aborted."""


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

    def uploads(self):
        client, items, cursor = self.client, [], ""
        while True:
            page, cursor = self.s(lambda token: client.@@ll_uploads_list(«token, cursor, 50»))
            items += page
            if not cursor:
                return items

    def begin(self, day, title, key):
        client, lost = self.client, False
        while True:
            try:
                return self.s(lambda token: client.@@ll_upload_begin(«token, day, title, key»))
            except liftlog.Retryable:
                lost = True
            except liftlog.Conflict:
                # Only an earlier attempt whose answer was lost holds the key now.
                if not lost:
                    raise
                return next(u.id for u in self.uploads() if u.key == key and u.state == "open")

    def add(self, upload, have, exercise, grams, reps):
        client = self.client
        while True:
            try:
                return self.s(lambda token: client.@@ll_upload_add(«token, upload, exercise, grams, reps»))
            except liftlog.Retryable:
                if self.s(lambda token: client.@@ll_upload_get(«token, upload»)).lines == have + 1:
                    return have + 1
            except liftlog.Failed:
                raise Broken()

    def commit(self, upload):
        client, retried = self.client, False
        while True:
            try:
                return self.s(lambda token: client.@@ll_upload_commit(«token, upload»))
            except liftlog.Retryable:
                retried = True
            except liftlog.Conflict:
                if not retried:
                    raise
                return self.s(lambda token: client.@@ll_upload_get(«token, upload»)).workout
            except liftlog.Failed:
                raise Broken()

    def abort(self, upload):
        self.s(lambda token: self.client.@@ll_upload_abort(«token, upload»))

    def run(self, day, title, key, lines):
        """The new workout's id, None if something is invalid, or 0 if every attempt failed."""
        for _ in range(ATTEMPTS):
            try:
                upload = self.begin(day, title, key)
            except liftlog.Invalid:
                return None
            try:
                for i, (exercise, grams, reps) in enumerate(lines):
                    self.add(upload, i, exercise, grams, reps)
                return self.commit(upload)
            except liftlog.Invalid:
                self.abort(upload)
                return None
            except Broken:
                self.abort(upload)
        return 0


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
    me = s(lambda token: client.@@ll_whoami(«token»))
    out = []
    for u in im.uploads():
        if u.state != "committed":
            im.abort(u.id)
            out.append(f"aborted {u.id}")
    exercises, imported = {}, 0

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
        workout = im.run(day, title, key, [(exercises[n], g, r) for n, g, r in sets])
        if workout is None:
            out.append(f"{key}: invalid")
        elif workout == 0:
            out.append(f"{key}: failed")
        else:
            out.append(f"{key}: imported as {workout}")
            imported += 1
    out.append(f"imported {imported}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
