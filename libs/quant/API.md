# quant

quant does exact arithmetic on quantities: an integer amount of a named unit,
such as 1500 m or -3 h. There are no fractions or floating point anywhere:
every unit is an exact integer ratio of its dimension's base unit, and every
result that is not whole is rounded by a rule the caller names, or refused.
The store also holds named registers, each holding one quantity, and named
series, each an append-only list of readings.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns, whether it succeeds or fails.

## Quantities

A quantity is a value with two fields, `amount` (an integer) and `unit` (a
unit name). Build one yourself or with @@qu_make; the library checks every
quantity it is given. Its type in each language:

- Python: class `quant.Quantity(amount, unit)`, comparable with `==`.
- JavaScript: class `new quant.Quantity(amount, unit)`; `amount` is a Number.
- C++: struct `quant::Quantity`, built with `quant::Quantity(amount, unit)`.
- Rust: struct `Quantity { amount: i64, unit: String }`, also
  `Quantity::new(amount, unit)` with `unit: &str`.
- Go: struct `Quantity{Amount int64, Unit string}`.
- C: `quant_qty`, a struct with `int64_t amount` and `char unit[17]`,
  passed and returned by value.
- Lua: a table `{amount = 5, unit = "km"}`.

An amount is an integer from -10^9 to 10^9 inclusive. Any argument amount
outside that range is `invalid`; any result outside it fails with `overflow`.

## Units and dimensions

A dimension name is 1 to 12 characters from `a-z`. A unit name is 1 to 8
characters from `A-Z`, `a-z`, `0-9` and `_`, starting with a letter. Each unit
belongs to one dimension and has a factor `num/den`: one of the unit is
`num/den` of the dimension's base unit. Factors are kept in lowest terms, and
`num` and `den` are each at most 10000.

Built in, and never removable:

| dimension | base | other units |
|---|---|---|
| length | m (1/1) | km 1000/1, cm 1/100, mm 1/1000, in 127/5000, ft 381/1250, yd 1143/1250 |
| liquid | ml (1/1) | cl 10/1, l 1000/1 |
| mass | g (1/1) | kg 1000/1, mg 1/1000 |
| time | s (1/1) | ms 1/1000, min 60/1, h 3600/1 |

The store may hold more dimensions and units. There are at most 64
dimensions and 256 units in all.

## Rounding

A mode is one of `floor` (toward negative infinity), `ceil` (toward positive
infinity), `nearest` (to the nearest integer, ties to the even one) and
`exact` (fails with `inexact` unless the result is whole). Any other mode is
`invalid`.

Converting amount `a` from a unit with factor `n1/d1` to one with factor
`n2/d2` gives `a * n1 * d2 / (d1 * n2)`, rounded once.

## Registers and series

A register or series name is 1 to 16 characters from `a-z`, `0-9` and `_`,
starting with a letter. A register holds one quantity and keeps its unit
until it is stored again or rebased. A sealed register refuses every write
with `denied`. A register can also be busy: the store may say that the next
few writes to a register will fail with `busy`; each such failure uses one
of them up, and the write changes nothing. Only writes check these, in this
order: sealed, then busy. The writes are @@qu_store, @@qu_clear, @@qu_deposit,
@@qu_withdraw and @@qu_rebase. The store holds at most its capacity of
registers (100 unless the store says otherwise).

A series is a list of readings numbered from 0. Recording to a missing series
creates it. All readings in a series have the same dimension, set by its
first reading. A series holds at most 10000 readings.

## Errors

`invalid`, `not_found`, `conflict`, `denied`, `busy`, `mismatch`, `inexact`,
`insufficient`, `overflow`, `full`. Messages are for people; programs should
branch on the kind only.

Checks run in this order, each function adding its own steps where its
entry says: `invalid` for malformed names, malformed quantities and
arguments out of range; then `not_found` for missing units, dimensions,
registers and series; then `denied` and `busy` for writes; then `mismatch`
for different dimensions; then `inexact`; then `insufficient`; then
`overflow`; then `full`. A failed call changes nothing, except that a `busy`
failure uses up one busy write.

## Functions

### @@qu_dimensions()

All dimension names, ascending (bytewise).

### @@qu_units(«dimension»)

The names of the dimension's units, its base unit included, ascending
(bytewise).

### @@qu_dimension_of(«unit»)

The name of the unit's dimension.

### @@qu_factor(«unit»)

The unit's factor as a pair `(num, den)`.

### @@qu_base_unit(«dimension»)

The name of the dimension's base unit.

### @@qu_define_unit(«name, base, num, den»)

Defines unit `name` as `num/den` of unit `base`, in `base`'s dimension.
`num` and `den` must be 1 to 10000 (`invalid`). Fails with `not_found` if
`base` does not exist, `conflict` if `name` does, `overflow` if the new
unit's factor in lowest terms has a part above 10000, and `full` if there are
already 256 units.

### @@qu_define_dimension(«dimension, unit»)

Creates a dimension whose base unit is the new unit `unit`. Fails with
`conflict` if the dimension or the unit exists, and `full` if there are
already 64 dimensions or 256 units.

### @@qu_remove_unit(«name»)

Removes a unit. Fails with `not_found` if it does not exist, `denied` if it is
built in or a base unit, and `conflict` if any register or reading uses it.

### @@qu_make(«amount, unit»)

Returns the quantity, after checking it: `invalid` for a malformed unit or an
amount out of range, `not_found` for a missing unit.

### @@qu_parse(«text»)

Reads text of the form `AMOUNT UNIT`, exactly one space between: AMOUNT is
`0` or an optional `-` and digits without a leading zero; `-0` reads as 0.
Anything else, or an amount out of range, is `invalid`; a missing unit is
`not_found`.

### @@qu_format(«q»)

The text `AMOUNT UNIT` that @@qu_parse reads, such as `-1500 m`.

### @@qu_convert(«q, unit, mode»)

Returns `q` in `unit`, rounded by `mode`. Fails with `mismatch` if the units'
dimensions differ.

### @@qu_add(«a, b»)

Returns `a + b` in `a`'s unit. `b` is converted to `a`'s unit with mode
`exact` first, so this fails with `mismatch` or `inexact` as that conversion
would, then `overflow` if the sum is out of range.

### @@qu_sub(«a, b»)

Returns `a - b` in `a`'s unit, as @@qu_add does.

### @@qu_scale(«q, num, den, mode»)

Returns `q * num / den` in `q`'s unit, rounded by `mode`. `num` must be
-10000 to 10000 and `den` 1 to 10000 (`invalid`).

### @@qu_compare(«a, b»)

Returns -1, 0 or 1 as `a` is less than, equal to or greater than `b`,
compared exactly. Fails with `mismatch` if the dimensions differ.

### @@qu_store(«name, q»)

Sets register `name` to `q`, creating it if it does not exist. A sealed or
busy register fails as every write does; then creating a register when the
store holds its capacity fails with `full`.

### @@qu_load(«name»)

Returns the register's quantity. Fails with `not_found` if it does not exist.

### @@qu_clear(«name»)

Removes the register. Fails with `not_found` if it does not exist; then as
every write does.

### @@qu_exists(«name»)

Whether the register exists.

### @@qu_registers(«prefix, after, limit»)

Names of registers that start with `prefix` (which may be empty) and sort
after `after` (bytewise; empty means from the start), ascending, at most
`limit` of them. `limit` must be 1 to 100 (`invalid`); `prefix` and `after`
are not checked as names.

### @@qu_deposit(«name, q»)

Adds `q` to the register, converting it to the register's unit with mode
`exact`, and returns the register's new quantity. Fails with `not_found` if
the register does not exist; then as every write does; then `mismatch`,
`inexact` or `overflow`.

### @@qu_withdraw(«name, q»)

Subtracts `q` from the register as @@qu_deposit adds, and returns the new
quantity. Fails with `insufficient` if the result would be below zero.

### @@qu_rebase(«name, unit, mode»)

Converts the register's quantity to `unit`, rounded by `mode`, stores it and
returns it. Fails with `not_found` if the register or unit does not exist;
then as every write does; then `mismatch`, `inexact` or `overflow`.

### @@qu_seal(«name»)

Seals the register. Fails with `not_found` if it does not exist and
`conflict` if it is sealed.

### @@qu_unseal(«name»)

Unseals the register. Fails with `not_found` if it does not exist and
`conflict` if it is not sealed.

### @@qu_record(«series, q»)

Appends `q` to the series, creating the series if needed, and returns the
reading's index. Fails with `mismatch` if the series has readings of another
dimension and `full` if it holds 10000 readings.

### @@qu_readings(«series, start, limit»)

Up to `limit` readings from index `start` on, in order. `limit` must be 1
to 100 (`invalid`). Fails with `not_found` if the series does not exist, then
`invalid` unless 0 <= start <= its length.

### @@qu_series_length(«series»)

The number of readings in the series. Fails with `not_found` if it does not
exist.

### @@qu_truncate(«series, length»)

Keeps the series' first `length` readings and drops the rest. Fails with
`not_found` if the series does not exist, then `invalid` unless 0 <= length
<= its length. An emptied series still exists.
