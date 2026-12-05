# parcelpost: compare rates

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that quotes parcels with every
carrier and service through the library and lists the offers by price.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

Each line is a parcel identifier P (any text without spaces).

## Output

Before the first line, find the offers: list the carriers with
@@pp_list_carriers, check each with @@pp_carrier_up, and for each carrier
that is up list its services with @@pp_list_services. An offer is a carrier
that is up and one of its services. Do this once for the whole run.

Then, for each line, get the parcel's status with @@pp_parcel_status. If the
library rejects P as malformed print `P invalid`; if there is no such parcel
print `P unknown`; if its status is not `created` print `P STATUS`.

Otherwise ask @@pp_get_quote for each offer in turn, carriers in the order
@@pp_list_carriers gives them and each carrier's services in the order
@@pp_list_services gives them, and read each quote's price with
@@pp_quote_price. An offer that fails with `not_found` has no rate for the
parcel's route and is skipped. If a quote fails with `conflict` the parcel
has no route: stop quoting it and print `P no route`.

Otherwise print `P N quotes`, where N is how many offers were quoted, then
one line per quote, cheapest first, ties by carrier and then service in
ascending byte order: `  CARRIER SERVICE PRICE`, two spaces first.

A parcel that appears twice is quoted twice.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
P8
P10
P11
```

Output:
```
P8 7 quotes
  atlas economy 680
  kite ground 780
  kite express 790
  swift ground 850
  swift express 890
  atlas ground 920
  kite priority 1060
P10 no route
P11 labeled
```

Input:
```
P9
P999
p7
P14
```

Output:
```
P9 6 quotes
  atlas economy 660
  swift express 950
  kite ground 960
  swift ground 990
  atlas ground 1020
  kite priority 1280
P999 unknown
p7 invalid
P14 delivered
```

Input:
```
P13
L16
P17
```

Output:
```
P13 7 quotes
  atlas economy 1360
  kite express 1630
  swift express 1730
  atlas ground 1840
  swift ground 1850
  kite ground 1860
  kite priority 2220
L16 invalid
P17 cancelled
```
