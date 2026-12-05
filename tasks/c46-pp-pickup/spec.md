# parcelpost: ship and pick up batches

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that labels batches of
parcels and books pickups for them through the library, undoing a batch
that cannot be completed.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The input is a list of shipments, numbered from 1. Each is a header line,
one or more parcel lines, and a line `end`:

```
shipment ACCOUNT ORIGIN DAY
TO WEIGHT LENGTH WIDTH HEIGHT CARRIER SERVICE
end
```

ORIGIN and TO are address identifiers; DAY, WEIGHT, LENGTH, WIDTH and
HEIGHT are integers that fit in 32 bits. Fields have no spaces.

## A shipment

1. For each parcel line K (counting from 1), in order: create the parcel
   for ACCOUNT with @@pp_create_parcel, route it from ORIGIN to TO with
   @@pp_set_route, quote it with @@pp_get_quote and buy its label with
   @@pp_buy_label. If the purchase fails with `retryable`, try again, up to
   3 failed tries for the parcel; if it fails with `expired`, get a fresh
   quote and try again (not a failed try).
2. If any of these calls fails (a third `retryable` included), print
   `shipment N failed at parcel K: KIND`, where KIND is the error kind, and
   undo the shipment: void each label bought so far for it, in order, with
   @@pp_void_label, trying again on `retryable` up to 3 failed tries per
   label. If a label cannot be voided, print `  stuck L` (two spaces, then
   the label) and leave its parcel alone. Cancel every other parcel the
   shipment created with @@pp_cancel_parcel. The shipment is done.
3. Otherwise book a pickup for ACCOUNT at ORIGIN on DAY with
   @@pp_create_pickup. If that fails print
   `shipment N not picked up: KIND`. Otherwise add the parcels to it in
   order with @@pp_pickup_add and complete it with @@pp_complete_pickup,
   trying again on `retryable` up to 3 failed tries. On success print
   `shipment N picked up K COUNT`, the pickup and the number of parcels it
   accepted; after a third failed try cancel the pickup with
   @@pp_cancel_pickup and print `shipment N not picked up: retryable`.
4. Either way, for each parcel in order print `  P TRACKING PRICE` (two
   spaces first): the parcel, its label's tracking number and price.

Use the library for every check: do not validate identifiers, days, sizes,
carriers or services yourself.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
shipment delta A1 3
A2 1200 30 20 10 atlas ground
A3 800 10 10 10 kite ground
end
shipment delta A2 4
A1 500 10 10 10 atlas express
end
```

Output:
```
shipment 1 picked up K19 2
  P15 ATLAS000016 755
  P17 KITE000018 690
shipment 2 not picked up: retryable
  P20 ATLAS000021 590
```

Input:
```
shipment delta A1 7
A2 1200 30 20 10 atlas ground
end
shipment ember A4 9
A5 2000 20 20 20 atlas ground
A5 2000 20 20 20 comet ground
end
shipment delta A4 9
A5 100 5 5 5 atlas ground
end
```

Output:
```
shipment 1 not picked up: conflict
  P15 ATLAS000016 755
shipment 2 failed at parcel 2: unavailable
shipment 3 failed at parcel 1: denied
```

Input:
```
shipment delta A1 5
A2 100 5 5 5 atlas ground
A3 100 5 5 5 comet ground
end
shipment delta A1 6
A2 100 5 5 5 atlas ground
A3 100 5 5 5 kite teleport
end
shipment delta A1 5
A2 100 5 5 5 atlas ground
A3 100 5 5 5 atlas ground
end
```

Output:
```
shipment 1 failed at parcel 2: unavailable
  stuck L16
shipment 2 failed at parcel 2: not_found
shipment 3 picked up K25 2
  P21 ATLAS000022 590
  P23 ATLAS000024 590
```
