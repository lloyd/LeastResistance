# parcelpost: track parcels

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that looks up tracking numbers
through the library and prints each parcel's tracking history. Connect once
and make every call through the client: the tests check the library's final
state, and a run may make at most twice the calls a careful solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

Each line is a tracking number T (any text without spaces).

## Output

For each line, find the parcel with @@pp_find_tracking. If the library
rejects T as malformed print `T invalid`; if no active label has that
tracking number print `T unknown`.

Otherwise print `T P STATUS`, where P is the parcel and STATUS its status;
when the parcel is held, add a space and the hold reason. Then print every
event of the parcel's history, oldest first, one line each:
`  N CODE PLACE`, two spaces, then N counting from 1. Read the history with
@@pp_history in pages of 20 events, each call starting after the events
already read, until a page comes back short.

A tracking number that appears twice is looked up twice. Use the library
for every check: do not validate tracking numbers yourself.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
SWIFT000009
KITE000011
atlas000004
```

Output:
```
SWIFT000009 P8 labeled
  1 create -
  2 label -
KITE000011 P10 in_transit
  1 create -
  2 label -
  3 accept van_7
  4 depart hub_south
  5 arrive hub_north
  6 depart hub_south
  7 arrive depot
  8 depart sorting
  9 arrive van_7
  10 depart airport
  11 arrive dock_2
  12 depart hub_north
  13 arrive hub_south
  14 depart depot
  15 arrive sorting
  16 depart van_7
  17 arrive airport
  18 depart dock_2
  19 arrive hub_north
  20 depart hub_south
  21 arrive depot
  22 depart sorting
  23 arrive van_7
atlas000004 invalid
```

Input:
```
SWIFT000017
KITE000013
SWIFT000015
ZZZ999999
```

Output:
```
SWIFT000017 unknown
KITE000013 P12 delivered
  1 create -
  2 label -
  3 accept hub_north
  4 depart hub_south
  5 out hub_south
  6 miss hub_north
  7 out hub_north
  8 deliver depot
SWIFT000015 P14 held weather
  1 create -
  2 label -
  3 accept van_7
  4 depart depot
  5 depart depot
  6 depart airport
  7 hold weather
ZZZ999999 unknown
```

Input:
```
PONY000019
ATLAS4
KITE000021
```

Output:
```
PONY000019 P18 out_for_delivery
  1 create -
  2 label -
  3 accept dock_2
  4 depart depot
  5 depart van_7
  6 arrive sorting
  7 out sorting
  8 miss van_7
  9 out airport
ATLAS4 invalid
KITE000021 P20 lost
  1 create -
  2 label -
  3 accept dock_2
  4 depart dock_2
  5 depart airport
  6 arrive sorting
  7 lose hub_south
```
