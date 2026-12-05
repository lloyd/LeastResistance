import sys

import ledger


def parse_amount(text, scale):
    """Minor units, or None if the amount has more decimals than the scale."""
    neg = text.startswith("-")
    whole, _, frac = text.lstrip("-").partition(".")
    if len(frac) > scale:
        return None
    v = int(whole) * 10**scale + int(frac.ljust(scale, "0") or "0")
    return -v if neg else v


def blocks(text):
    cur = None
    for line in text.splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "txn":
            cur = (f[1], f[2], f[3], [])
        elif f[0] == "end":
            yield cur
        else:
            cur[3].append((f[0], f[1]))


def main():
    client = ledger.connect()
    currency, scales, out = {}, {}, []
    counts = {"posted": 0, "failed": 0, "skipped": 0}

    def report(key, text, what):
        out.append(f"{key}: {text}")
        counts[what] += 1

    for key, day, memo, lines in blocks(sys.stdin.read()):
        try:
            seq = client.@@lg_entry_by_key(«key»)
            report(key, f"exists {seq}", "skipped")
            continue
        except ledger.NotFound:
            pass
        except ledger.Error as e:
            report(key, e.kind, "failed")
            continue
        amounts, failure = [], None
        for account, text in lines:
            try:
                if account not in currency:
                    currency[account] = client.@@lg_account_currency(«account»)
                code = currency[account]
                if code not in scales:
                    scales[code] = client.@@lg_currency_scale(«code»)
            except ledger.Error as e:
                failure = e.kind
                break
            amount = parse_amount(text, scales[code])
            if amount is None:
                failure = "bad amount"
                break
            amounts.append(amount)
        if failure:
            report(key, failure, "failed")
            continue
        try:
            draft = client.@@lg_new_draft(«memo»)
        except ledger.Error as e:
            report(key, e.kind, "failed")
            continue
        try:
            for (account, _), amount in zip(lines, amounts, strict=True):
                client.@@lg_draft_add(«draft, account, amount»)
            seq = client.@@lg_post(«draft, key, int(day.replace("-", ""))»)
            report(key, f"posted {seq}", "posted")
        except ledger.Error as e:
            client.@@lg_draft_discard(«draft»)
            report(key, e.kind, "failed")
    out.append(f"posted {counts['posted']} failed {counts['failed']} skipped {counts['skipped']}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
