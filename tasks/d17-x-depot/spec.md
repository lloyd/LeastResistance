# gridline + quant + parcelpost + ledger: ship from the warehouse

Your workspace holds four libraries: gridline, a library of tile maps
(`gridline.md`), quant, exact arithmetic on quantities (`quant.md`),
parcelpost, a shipping service (`parcelpost.md`), and ledger, a
double-entry bookkeeping library (`ledger.md`). A warehouse floor is a
gridline map whose bins hold stock; quant knows what each item weighs and
costs and keeps the value of the stock; parcelpost ships; the ledger books
each shipment. Write a program that fills a batch of orders, keeping the
four stores consistent: stock leaves its bins, the stock value drops and a
label stays bought only for an order that is booked, and every order is
booked at most once however often the program runs (an earlier run may
have handled some of the orders).

Connect to each library once and go through the clients for everything: the
tests check all four libraries' final state, and a run may make at most
twice the calls a careful solution makes on each library. The stores start
from `gridline_fixture.txt`, `quant_fixture.txt`, `parcelpost_fixture.txt`
and `ledger_fixture.txt` in the workspace. Hidden tests use other stores,
so do not assume their contents.

## Input

```
account NAME
dock ADDRESS
map MAP
value REGISTER
date DATE
order ID SKU QTY TO LENGTH WIDTH HEIGHT CARRIER SERVICE
...
```

NAME is the warehouse's shipping account and ADDRESS its dock, the address
every parcel ships from. MAP is the warehouse map, REGISTER the quant
register holding the stock value, DATE an integer `YYYYMMDD`. Each `order`
line asks to ship QTY (a positive integer) units of item SKU (an integer)
to address TO in a parcel with the given sides, by CARRIER and SERVICE.
Every value is a single word, not necessarily a valid one.

## The warehouse

Read the map once, before the first order: its extent (@@gl_extent), its
`sku` and `stock` layers, each with one @@gl_read_rect of the whole map, and
its locks (@@gl_locks). If any of these fails, print `map: KIND` and stop.

A cell whose `sku` value is not 0 is a bin holding that item; its `stock`
value is how many units it holds. Bins inside a lock are being counted and
are not used. The bins of an item are its unlocked bins in row-major order
(row by row from the top, left to right in each row). Keep track of every
bin's stock yourself after the first read.

Item SKU's unit mass is the quant register `mass_SKU` and its unit cost the
register `cost_SKU`. Load each item's two registers (mass first) the first
time an order needs them, once per run; if a load fails, every order of
that item gets the failure's kind.

## Each order

Handle the orders in order and print one line for each, `ID: RESULT`. The
order's entry in the books has the idempotency key `ord:ID`.

1. Look the key up with @@lg_entry_by_key. If an entry has it, the order was
   booked before: RESULT is `booked SEQ` with its sequence number. If the
   books reject the key, RESULT is `invalid`.
2. Load the item. Its weight is the unit mass scaled by QTY (@@qu_scale,
   `exact`) converted to `g` rounding up (`ceil`); its cost is the unit cost
   scaled by QTY (`exact`) converted to `ct` with mode `exact`; work them
   out in that order. If a quant call fails, RESULT is its kind.
3. Pick the stock: go through the item's bins in order, skipping empty ones,
   taking from each as many units as it holds and the order still needs,
   until QTY are planned. If the bins hold too few, RESULT is `short` and
   nothing is taken. Otherwise take each planned amount with @@gl_shift on
   the bin's 1 by 1 rect of the `stock` layer, in plan order. A shift that
   fails with `busy` is tried again, up to 3 tries in all; if the third is
   busy too, or a shift fails any other way, put back what was taken and
   RESULT is the failure's kind.
4. Create the parcel for the account with the order's weight and sides
   (@@pp_create_parcel). Route it from the dock to TO, quote it for CARRIER
   and SERVICE, and buy the label with that quote at once. If buying fails
   with `retryable`, buy again; after the third `retryable` the label has
   failed. If buying fails with `expired`, get a fresh quote and buy with
   it; that does not count as a failed try. If creating the parcel fails,
   put back the stock; if a later step fails, cancel the parcel and put back
   the stock. RESULT is the failure's kind (`retryable` when the label
   failed three times).
5. Withdraw the cost, as a quantity in `ct`, from the stock value register
   (@@qu_withdraw). If it fails with `busy`, try again, up to 3 tries in
   all. If it fails for good, void the label, cancel the parcel, put back
   the stock, and RESULT is `unvalued KIND`.
6. Book it: open a draft with the memo `ord`, add the lines `cogs` the cost,
   `inventory` minus the cost, `shipping:CARRIER` the label's price, and
   `postage` minus the price, in that order, and post it with the key and
   DATE. If the post fails with `retryable`, post the same draft with the
   same key again, up to 3 posts in all; if all 3 fail, look the key up once
   more, and if an entry has it the last post committed after all. RESULT
   is `shipped PARCEL LABEL weight W cost C price P as SEQ`.
7. If booking fails for good (any ledger failure, or 3 retryable posts that
   did not commit), discard the draft, deposit the cost back into the stock
   value register, void the label, cancel the parcel, put back the stock,
   and RESULT is `voided KIND` (`retryable` when the posts did not commit).

To put back stock, shift each bin that was taken from by the amount taken,
in the order taken. Putting back, depositing back and voiding a label
repeat a call that fails with `busy` or `retryable` until it succeeds.
Never leave a draft open, and leave drafts you did not open alone.

After the last order print `shipped N cost C postage P value V`: how many
orders were shipped and booked in this run, the sum of their costs and of
their label prices, and the stock value register's quantity as
@@qu_format writes it (load it with @@qu_load), or the kind of the
failure.

KIND is always the failure's kind as the library's reference names it. Use
the libraries for every check: do not validate names, identifiers,
quantities, sizes, carriers or keys yourself.

## Examples

These use the stores in the fixture files of the workspace.

Input:
```
account crane
dock A1
map aisle
value value
date 20260315
order o1 101 3 A2 30 20 10 arrow ground
order o2 102 2 A3 20 20 20 arrow rapid
order o3 103 3 A2 10 10 10 arrow ground
order o4 104 16 A4 40 30 30 arrow ground
order o5 101 6 A3 30 20 10 arrow ground
order o6 105 1 A2 10 10 10 arrow ground
order o1 101 3 A2 30 20 10 arrow ground
```

Output:
```
o1: booked 2
o2: shipped P8 L9 weight 1500 cost 2400 price 470 as 3
o3: inexact
o4: busy
o5: shipped P10 L11 weight 5444 cost 7500 price 700 as 4
o6: not_found
o1: booked 2
shipped 2 cost 9900 postage 1170 value 236350 ct
```

Input:
```
account crane
dock A1
map aisle
value value
date 20260315
order o7 103 2 A2 10 10 10 comet ground
order o8 106 8 A3 60 40 40 arrow ground
order o9 104 2 A1 20 20 20 arrow ground
order o10 101 20 A2 30 20 10 kite economy
order o11 102 1 A4 20 20 20 arrow priority
order o12 101 2 A3 20 10 10 arrow rapid
order o13 107 1 A3 20 10 10 arrow rapid
```

Output:
```
o7: unavailable
o8: invalid
o9: bad_address
o10: short
o11: not_found
o12: shipped P11 L12 weight 1815 cost 2500 price 470 as 3
o13: not_found
shipped 1 cost 2500 postage 470 value 243750 ct
```

Input:
```
account crane
dock A1
map aisle
value value
date 20260315
order b0 102 2 A2 20 20 20 arrow ground
order b1 102 3 A3 20 20 20 arrow ground
order b2 102 4 A4 20 20 20 arrow ground
order b3 102 5 A2 20 20 20 arrow ground
order b4 102 6 A3 20 20 20 arrow ground
order b5 102 7 A4 20 20 20 arrow ground
```

Output:
```
b0: shipped P8 L9 weight 1500 cost 2400 price 500 as 3
b1: shipped P10 L11 weight 2250 cost 3600 price 550 as 4
b2: shipped P12 L13 weight 3000 cost 4800 price 550 as 5
b3: busy
b4: voided retryable
b5: retryable
shipped 3 cost 10800 postage 1600 value 235450 ct
```
