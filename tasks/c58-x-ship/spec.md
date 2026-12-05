# parcelpost + ledger: ship orders and book their cost

Your workspace holds two libraries: parcelpost, a shipping service library,
with its reference in `parcelpost.md`, and ledger, a double-entry
bookkeeping library, with its reference in `ledger.md`. Write a program that
ships a batch of orders and books what each label cost, keeping the two
consistent: a label stays bought only if its cost is booked, and every order
is booked at most once however often the program runs. Connect to each
library once and go through the clients for everything: the tests check both
libraries' final state, and a run may make at most twice the calls a careful
solution makes on each library.

The shipping store starts from `parcelpost_fixture.txt` and the books from
`ledger_fixture.txt` in the workspace. Hidden tests use other stores, so do
not assume their contents.

## Input

```
account NAME
date DATE
ship ID FROM TO WEIGHT LENGTH WIDTH HEIGHT CARRIER SERVICE
...
```

NAME is the shipping account, DATE an integer `YYYYMMDD`, FROM and TO
address identifiers, WEIGHT, LENGTH, WIDTH and HEIGHT integers that fit in
32 bits. Every value is a single word, not necessarily a valid one.

## Output

Each `ship` line is an order. Handle the orders in order and print one line
for each, starting with `ID: `. An order's entry in the books has the
idempotency key `ship:ID`.

1. Look the key up with @@lg_entry_by_key. If an entry has it, the order
   was shipped and booked before: print `ID: booked SEQ` with its sequence
   number and go on. If the books reject the key, print `ID: invalid` and go
   on.
2. Create the parcel for the account with @@pp_create_parcel. If that fails,
   print `ID: KIND` and go on.
3. Route it from FROM to TO, quote it for CARRIER and SERVICE, and buy the
   label with that quote at once. If buying fails with `retryable`, buy
   again; after the third `retryable` the label has failed. If buying fails
   with `expired`, get a fresh quote and buy with it; that does not count
   as a failed try. If any of these steps fails, cancel the parcel and print
   `ID: KIND` (`retryable` when the label failed three times).
4. Book the label's price: open a draft with the memo `ship`, add the lines
   `shipping:CARRIER` the price, then `postage` minus the price, and post it
   with the key and DATE. If the post fails with `retryable`, post the same
   draft with the same key again, up to 3 posts in all; if all 3 fail, look
   the key up once more, and if an entry has it the last post committed
   after all. When it is booked, print `ID: shipped P L PRICE as SEQ` with
   the parcel, the label, the price and the entry's sequence number.
5. If the booking fails for good (any other ledger failure, or 3 retryable
   posts that did not commit), discard the draft, void the label, repeating
   @@pp_void_label while it fails with `retryable`, cancel the parcel, and
   print `ID: voided KIND`, with KIND the ledger failure's kind (`retryable`
   when the posts did not commit).

KIND is always the failure's kind as the library's reference names it.
Never leave a draft open, and never book an order whose label you did not
keep.

After the last order print `shipped N cost C balance B`: how many orders were
shipped and booked in this run, the sum of their prices, and the account's
balance from @@pp_balance (or the kind of its failure).

Use the libraries for every check: do not validate names, identifiers,
sizes, carriers or keys yourself.

## Examples

These use the stores in `parcelpost_fixture.txt` and `ledger_fixture.txt`.

Input:
```
account crane
date 20260315
ship o1 A1 A2 1200 30 20 10 arrow ground
ship o3 A1 A2 2500 40 30 20 arrow ground
ship o4 A2 A4 900 20 20 20 arrow rapid
ship o5 A1 A2 700 10 10 10 swift rapid
ship o3 A1 A2 2500 40 30 20 arrow ground
```

Output:
```
o1: booked 2
o3: shipped P9 L10 1300 as 3
o4: shipped P11 L12 715 as 4
o5: voided not_found
o3: booked 3
shipped 2 cost 2015 balance 112340
```

Input:
```
account crane
date 20260315
ship o6 A1 A2 500 10 10 10 kite ground
ship o7 A1 A2 500 10 10 10 comet ground
ship o8 A1 A1 500 10 10 10 arrow ground
ship o9 A1 A2 70001 10 10 10 arrow ground
ship o10 A1 A999 500 10 10 10 arrow ground
ship o11 A1 A2 500 10 10 10 arrow teleport
ship O12 A1 A2 500 10 10 10 arrow ground
```

Output:
```
o6: voided closed
o7: unavailable
o8: bad_address
o9: invalid
o10: not_found
o11: not_found
O12: invalid
shipped 0 cost 0 balance 114355
```

Input:
```
account crane
date 20260401
ship b0 A1 A2 300 10 10 10 arrow ground
ship b1 A1 A2 400 10 10 10 arrow ground
ship b2 A1 A2 500 10 10 10 arrow ground
ship b3 A1 A2 600 10 10 10 arrow ground
ship b4 A1 A2 700 10 10 10 arrow ground
```

Output:
```
b0: shipped P9 L10 640 as 3
b1: shipped P11 L12 640 as 4
b2: shipped P13 L14 640 as 5
b3: retryable
b4: voided retryable
shipped 3 cost 1920 balance 112435
```
