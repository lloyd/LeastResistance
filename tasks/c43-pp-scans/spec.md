# parcelpost: scan parcels

Your workspace holds parcelpost, a shipping service library, with its
reference in `parcelpost.md`. Write a program that applies tracking scans,
holds and releases to parcels through the library and summarises where the
parcels end up.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `parcelpost_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

Each line is one of:

- `T scan CODE PLACE`
- `T hold REASON`
- `T release`

T is a tracking number (any text without spaces).

## Output

Find each tracking number's parcel with @@pp_find_tracking once, the first
time it appears; later lines with the same T reuse that answer. If the
library rejects T as malformed, print `T invalid` for each of its lines; if
no active label has that tracking number, print `T unknown` for each.

Otherwise apply the line to the parcel P:

- `scan`: @@pp_scan, then print `T STATUS`, the new status.
- `hold`: @@pp_hold, then print `T held`.
- `release`: @@pp_release, then print `T STATUS`, the status it returns to.

If the library refuses the transition (`illegal`) print `T rejected`; if it
rejects the code, place or reason as malformed print `T invalid`. Either way
the parcel is unchanged.

After the last line print `summary K`, where K is the number of different
parcels that lines were applied to (whether or not they succeeded). Then,
for each status in the order `created`, `labeled`, `in_transit`,
`out_for_delivery`, `delivered`, `held`, `lost`, `cancelled`, print
`  STATUS COUNT` (two spaces first) if COUNT, the number of those parcels in
that status at the end, is not 0. Ask @@pp_parcel_status only for parcels
whose status no successful line has told you.

Use the library for every check: do not validate tracking numbers, codes,
places or reasons yourself.

## Examples

These use the store in `parcelpost_fixture.txt`.

Input:
```
SWIFT000009 scan accept depot
SWIFT000009 scan out depot
SWIFT000013 hold customs
SWIFT000013 scan arrive hub_north
SWIFT000013 release
SWIFT000013 scan out van_7
SWIFT000013 scan deliver main_st
```

Output:
```
SWIFT000009 in_transit
SWIFT000009 out_for_delivery
SWIFT000013 held
SWIFT000013 rejected
SWIFT000013 in_transit
SWIFT000013 out_for_delivery
SWIFT000013 delivered
summary 2
  out_for_delivery 1
  delivered 1
```

Input:
```
SWIFT000023 scan accept depot
SWIFT000011 scan fly depot
SWIFT000011 scan accept Depot
SWIFT000011 scan accept depot
KITE000019 release
KITE000019 release
NOPE000001 scan out x
nope scan out x
```

Output:
```
SWIFT000023 unknown
SWIFT000011 invalid
SWIFT000011 invalid
SWIFT000011 in_transit
KITE000019 in_transit
KITE000019 rejected
NOPE000001 unknown
nope invalid
summary 2
  in_transit 2
```

Input:
```
KITE000017 scan miss dock_2
KITE000017 hold weather
SWIFT000021 scan arrive depot
SWIFT000015 scan lose airport
SWIFT000015 scan arrive airport
```

Output:
```
KITE000017 in_transit
KITE000017 held
SWIFT000021 rejected
SWIFT000015 lost
SWIFT000015 rejected
summary 3
  delivered 1
  held 1
  lost 1
```
