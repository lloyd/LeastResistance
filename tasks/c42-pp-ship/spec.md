# parcelpost: ship orders

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that sets up an account and
ships its orders through the library.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `account NAME`. Each later line is one command:

- `deposit AMOUNT`
- `address KEY COUNTRY POSTAL CITY`
- `order FROM TO WEIGHT LENGTH WIDTH HEIGHT CARRIER SERVICE`

AMOUNT, WEIGHT, LENGTH, WIDTH and HEIGHT are integers that fit in 32 bits.
KEY, FROM and TO are names for addresses, local to the input.

## Output

First check the account with @@pp_account_status. If it does not exist,
open it with @@pp_open_account and print `opened NAME`. If it is closed,
print `NAME closed` and stop: nothing else is printed.

Then, for each command:

- `deposit`: deposit the amount with @@pp_deposit and print
  `balance BALANCE`, the balance after it; if the library rejects the
  amount print `invalid amount`.
- `address`: add the address with @@pp_add_address and print `KEY A`, where
  A is the new address; KEY now names A. If the library rejects the address
  print `KEY bad address`; KEY then names nothing.
- `order`: orders are numbered from 1, failed ones included; print
  `order N: RESULT`. If FROM or TO names no address, RESULT is
  `unknown address` and the order makes no calls. Otherwise create the
  parcel with @@pp_create_parcel; if the library rejects its weight or a
  size, RESULT is `invalid parcel`. Otherwise route it from FROM to TO with
  @@pp_set_route, quote it with @@pp_get_quote and buy the label with
  @@pp_buy_label at once. If any of these fails, cancel the parcel with
  @@pp_cancel_parcel; RESULT is `bad route` for `bad_address`,
  `carrier down` for `unavailable`, `insufficient funds` for
  `insufficient`, and `no service` for any other kind. On success RESULT is
  `P TRACKING PRICE`: the parcel, the label's tracking number and its price.

Finally print `balance BALANCE`, the account's balance at the end.

Use the library for every check: do not validate amounts, addresses,
sizes, carriers or services yourself.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
account crane
address home DE 10115 berlin
address shop SE 11122 malmo
address moon XX 12345 tycho
order home shop 1200 30 20 10 atlas ground
order home moon 500 10 10 10 atlas ground
order shop home 2500 40 30 20 comet express
order home shop 800 10 10 10 kite express
order home home 800 10 10 10 kite express
```

Output:
```
home A11
shop A12
moon bad address
order 1: no service
order 2: unknown address
order 3: carrier down
order 4: P15 KITE000016 470
order 5: bad route
balance 80180
```

Input:
```
account newco
address a DE 10115 berlin
address b FR 75001 nice
deposit 1000
order a b 4000 50 40 30 atlas ground
deposit 0
deposit 5000
order a b 4000 50 40 30 atlas ground
order a b 100 5 5 5 kite teleport
```

Output:
```
opened newco
a A11
b A12
balance 1000
order 1: insufficient funds
invalid amount
balance 6000
order 2: P14 ATLAS000015 1325
order 3: no service
balance 4675
```

Input:
```
account ember
address x DE 1234 bremen
address y DE 12345 Bremen
address z NL 5432 utrecht
address w FR 75001 nice
order z w 70001 10 10 10 atlas ground
order z w 7000 10 10 10 zeppelin ground
order z w 7000 10 10 10 atlas economy
```

Output:
```
x bad address
y bad address
z A11
w A12
order 1: invalid parcel
order 2: no service
order 3: P14 ATLAS000015 1540
balance 41960
```
