import sys

import ledger

TRIES = 3


def sync(c, fid, day, debit, credit, amount, memo):
    """The text after "ID: " and which count it adds to."""
    key = f"feed:{fid}"
    try:
        return f"seen {c.@@lg_entry_by_key(«key»)}", "seen"
    except ledger.NotFound:
        pass
    draft = c.@@lg_new_draft(«memo»)
    try:
        c.@@lg_draft_add(«draft, debit, amount»)
        c.@@lg_draft_add(«draft, credit, -amount»)
        date = int(day.replace("-", ""))
        for tries in range(1, TRIES + 1):
            try:
                return f"posted {c.@@lg_post(«draft, key, date»)} tries {tries}", "posted"
            except ledger.Retryable:
                pass
    except ledger.Error:
        c.@@lg_draft_discard(«draft»)
        raise
    # A retryable failure may hide a commit, and only the key can tell.
    try:
        seq = c.@@lg_entry_by_key(«key»)
    except ledger.NotFound:
        c.@@lg_draft_discard(«draft»)
        return "gave up", "failed"
    return f"posted {seq} tries {TRIES}", "posted"


def main():
    c = ledger.connect()
    out = []
    counts = {"posted": 0, "seen": 0, "failed": 0}
    for line in sys.stdin.read().splitlines():
        if not line.strip():
            continue
        fid, day, debit, credit, amount, memo = line.split()
        try:
            msg, what = sync(c, fid, day, debit, credit, int(amount), memo)
        except ledger.Error as e:
            msg, what = e.kind, "failed"
        out.append(f"{fid}: {msg}")
        counts[what] += 1
    out.append(f"posted {counts['posted']} seen {counts['seen']} failed {counts['failed']}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
