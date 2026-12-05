# parcelpost: refunds and returns

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that refunds labels, ships
returns and prints account statements through the library.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

Each line is one of:

- `refund T`
- `return T`
- `statement ACCOUNT`

T is a tracking number and ACCOUNT an account name (any text without
spaces).

## Output

For `refund` and `return`, find T's parcel P with @@pp_find_tracking. If the
library rejects T as malformed print `refund T invalid` (or `return T
invalid`); if no active label has that tracking number print `refund T
unknown` (or `return T unknown`). Otherwise:

- `refund T`: void P's label, found with @@pp_parcel_label, with
  @@pp_void_label and print `refund T AMOUNT`, the amount refunded. If the
  library refuses (`conflict`, for example because the parcel is on its way)
  print `refund T in use`.
- `return T`: create the return parcel R with @@pp_create_return; if the
  library refuses (`conflict`) print `return T not returnable`. Otherwise
  read the carrier and service of P's label with @@pp_label_carrier, quote R
  with them with @@pp_get_quote, and buy R's label with @@pp_buy_label at
  once. If either fails with `unavailable`, `not_found` or `insufficient`,
  cancel R with @@pp_cancel_parcel and print `return T failed REASON`, where
  REASON is `carrier down`, `no service` or `insufficient funds`
  respectively. On success print `return T R TRACKING PRICE`, the tracking
  number and price of R's label.
- `statement ACCOUNT`: read the number of ledger entries with
  @@pp_ledger_size; if the library rejects the name print
  `statement ACCOUNT invalid`, and if there is no such account print
  `statement ACCOUNT unknown`. Otherwise print `statement ACCOUNT BALANCE`
  with the balance from @@pp_balance, then the last 5 ledger entries (all of
  them, if fewer), oldest first, as `  AMOUNT MEMO` (two spaces first), read
  with one @@pp_ledger call (none when there are no entries).

Use the library for every check: do not validate tracking numbers or
account names yourself.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
return SWIFT000008
refund PONY000012
refund SWIFT000014
return SWIFT000008
statement bolt
statement ember
```

Output:
```
return SWIFT000008 P23 SWIFT000024 630
refund PONY000012 895
refund SWIFT000014 in use
return SWIFT000008 not returnable
statement bolt 132815
  -630 L8
  -895 L12
  -2125 L16
  -630 L24
  895 L12
statement ember 150
  -2030 L18
  -4190 L20
  4190 L20
  -400 L22
  -74285 withdraw
```

Input:
```
return ATLAS000016
return KITE000022
refund PONY000012
refund PONY000012
return SWIFT000014
refund SWIFT000020
```

Output:
```
return ATLAS000016 failed carrier down
return KITE000022 failed insufficient funds
refund PONY000012 895
refund PONY000012 unknown
return SWIFT000014 not returnable
refund SWIFT000020 unknown
```

Input:
```
return ATLAS000010
return atlas000001
refund NOPE000001
statement nobody
statement No_Body
statement ember
```

Output:
```
return ATLAS000010 failed carrier down
return atlas000001 invalid
refund NOPE000001 unknown
statement nobody unknown
statement No_Body invalid
statement ember 150
  -2030 L18
  -4190 L20
  4190 L20
  -400 L22
  -74285 withdraw
```
