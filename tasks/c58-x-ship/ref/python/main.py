import sys

import ledger
import parcelpost

TRIES = 3
POSTAGE = "postage"


def buy(post, parcel, carrier, service):
    """Buys a label for the parcel, or raises the failure that ends trying."""
    quote = post.@@pp_get_quote(«parcel, carrier, service»)
    failed = 0
    while True:
        try:
            return post.@@pp_buy_label(«quote»)
        except parcelpost.Retryable:
            failed += 1
            if failed == TRIES:
                raise
        except parcelpost.Expired:
            quote = post.@@pp_get_quote(«parcel, carrier, service»)


def charge(books, draft, key, date):
    """The entry's sequence number, or None if no post committed."""
    for _ in range(TRIES):
        try:
            return books.@@lg_post(«draft, key, date»)
        except ledger.Retryable:
            pass
    # A retryable failure may hide a commit, and only the key can tell.
    try:
        return books.@@lg_entry_by_key(«key»)
    except ledger.NotFound:
        return None


def void(post, label):
    while True:
        try:
            return post.@@pp_void_label(«label»)
        except parcelpost.Retryable:
            pass


class Shipper:
    def __init__(self, account, date):
        self.post, self.books = parcelpost.connect(), ledger.connect()
        self.account, self.date = account, date
        self.shipped = self.cost = 0

    def order(self, oid, src, dst, dims, carrier, service):
        post, books = self.post, self.books
        key = f"ship:{oid}"
        try:
            return f"booked {books.@@lg_entry_by_key(«key»)}"
        except ledger.NotFound:
            pass
        except ledger.Error as e:
            return e.kind
        weight, length, width, height = dims
        try:
            parcel = post.@@pp_create_parcel(«self.account, weight, length, width, height»)
        except parcelpost.Error as e:
            return e.kind
        try:
            post.@@pp_set_route(«parcel, src, dst»)
            label = buy(post, parcel, carrier, service)
        except parcelpost.Error as e:
            post.@@pp_cancel_parcel(«parcel»)
            return e.kind
        price = post.@@pp_label_price(«label»)
        draft = books.@@lg_new_draft(«"ship"»)
        why = "retryable"
        try:
            books.@@lg_draft_add(«draft, f"shipping:{carrier}", price»)
            books.@@lg_draft_add(«draft, POSTAGE, -price»)
            seq = charge(books, draft, key, self.date)
        except ledger.Error as e:
            seq, why = None, e.kind
        if seq is None:
            books.@@lg_draft_discard(«draft»)
            void(post, label)
            post.@@pp_cancel_parcel(«parcel»)
            return f"voided {why}"
        self.shipped += 1
        self.cost += price
        return f"shipped {parcel} {label} {price} as {seq}"

    def balance(self):
        try:
            return self.post.@@pp_balance(«self.account»)
        except parcelpost.Error as e:
            return e.kind


def main():
    lines = [line.split() for line in sys.stdin.read().splitlines() if line.strip()]
    s = Shipper(lines[0][1], int(lines[1][1]))
    out = []
    for f in lines[2:]:
        dims = [int(x) for x in f[4:8]]
        out.append(f"{f[1]}: {s.order(f[1], f[2], f[3], dims, f[8], f[9])}")
    out.append(f"shipped {s.shipped} cost {s.cost} balance {s.balance()}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
