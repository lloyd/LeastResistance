import sys

import ledger

TRIES = 3


class Fixer:
    def __init__(self):
        self.c = ledger.connect()

    def retried(self, call, key):
        """The call's result, retried while the store says to; after the last
        try the key tells whether one committed. None if none did."""
        for _ in range(TRIES):
            try:
                return call()
            except ledger.Retryable:
                pass
        try:
            return self.c.@@lg_entry_by_key(«key»)
        except ledger.NotFound:
            return None

    def fix(self, seq, key, date, lines):
        c = self.c
        try:
            return f"already {c.@@lg_entry_by_key(«key»)}", "already"
        except ledger.NotFound:
            pass
        memo = c.@@lg_entry_memo(«seq»)
        draft = c.@@lg_new_draft(«memo»)
        rev_key = f"{key}:rev"
        try:
            for account, v in lines:
                c.@@lg_draft_add(«draft, account, v»)
            rev = self.retried(lambda: c.@@lg_reverse(«seq, rev_key, date»), rev_key)
        except ledger.Error:
            c.@@lg_draft_discard(«draft»)
            raise
        if rev is None:
            c.@@lg_draft_discard(«draft»)
            return "gave up", "failed"
        why = "retryable"
        try:
            new = self.retried(lambda: c.@@lg_post(«draft, key, date»), key)
        except ledger.Error as e:
            new, why = None, e.kind
        if new is not None:
            return f"reversed {seq} as {rev} posted {new}", "fixed"
        c.@@lg_draft_discard(«draft»)
        undo_key = f"{key}:undo"
        try:
            undo = self.retried(lambda: c.@@lg_reverse(«rev, undo_key, date»), undo_key)
        except ledger.Error:
            undo = None
        return (f"rolled back {why}" if undo is not None else f"rollback failed {why}"), "failed"


def main():
    blocks = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "fix":
            blocks.append((int(f[1]), f[2], int(f[3].replace("-", "")), []))
        elif f[0] != "end":
            blocks[-1][3].append((f[0], int(f[1])))
    fixer = Fixer()
    out = []
    counts = {"fixed": 0, "failed": 0, "already": 0}
    for seq, key, date, lines in blocks:
        try:
            msg, what = fixer.fix(seq, key, date, lines)
        except ledger.Error as e:
            msg, what = e.kind, "failed"
        out.append(f"{key}: {msg}")
        counts[what] += 1
    out.append(f"fixed {counts['fixed']} failed {counts['failed']} already {counts['already']}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
