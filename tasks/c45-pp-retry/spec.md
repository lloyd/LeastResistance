# parcelpost: buy labels with retries

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that buys a label for each
parcel through the library, trying carriers in turn and riding out
transient failures.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

Each line is `P SERVICE CARRIER...`: a parcel, a service name and one or
more carrier names, all without spaces.

## Output

For each line, try the carriers in the order given. For a carrier, quote
the parcel with @@pp_get_quote for that carrier and the service:

- If the quote fails with `unavailable`, `not_found` or `invalid`, go on to
  the next carrier.
- If it fails with `conflict` (the parcel is not ready to ship), print
  `P not ready`; the line is done.

Then buy the label with @@pp_buy_label using the quote:

- On success print `P TRACKING PRICE`, the label's tracking number and
  price; the line is done.
- On `retryable`, try again. After the third `retryable` for the same
  carrier, go on to the next carrier.
- On `expired`, get a fresh quote for the same carrier and service and try
  again; this does not count as a failed try.
- On `insufficient` print `P insufficient funds`; the line is done.

If every carrier has been tried, print `P failed`.

Quotes expire after a few calls, perhaps after one: buy as soon as you
have a quote, and do not check a quote before using it.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
P13 ground atlas kite
P14 ground atlas kite
P16 express kite swift
```

Output:
```
P13 ATLAS000018 1975
P14 failed
P16 not ready
```

Input:
```
P8 ground comet atlas
P15 ground atlas
P16 ground atlas
P9 priority atlas zeppelin swift
```

Output:
```
P8 ATLAS000018 610
P15 not ready
P16 not ready
P9 SWIFT000019 2000
```

Input:
```
P13 economy swift
P13 economy swift
P8 teleport atlas kite swift
```

Output:
```
P13 failed
P13 failed
P8 failed
```
