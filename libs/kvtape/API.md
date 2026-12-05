# kvtape

kvtape stores named tapes. A tape is an append-only log of records; each
record either puts a key to a value or deletes a key. A key is live when its
latest record is a put. Offsets number a tape's records from 0.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns.

Names and keys:

- A tape name is 1 to 16 characters from `a-z`, `0-9` and `_`.
- A key is 1 to 32 characters from `a-z`, `0-9`, `_`, `.`, `:` and `-`.
- A value is an integer with absolute value below 2^53.

Checks run in this order: a malformed tape name or key fails with `invalid`;
then a missing tape fails with `not_found`; then the function's own checks.

## Functions

### @@create(«tape»)

Creates an empty tape. Fails with `conflict` if it exists.

### @@open(«tape»)

Checks that a tape exists. Fails with `not_found` if it does not. Returns nothing.

### @@put(«tape, key, value»)

Appends a put record. Returns its offset. Fails with `invalid` for a value
out of range.

### @@get(«tape, key»)

Returns the value of a live key. Fails with `not_found` for a missing tape
or a key that is not live.

### @@remove(«tape, key»)

Appends a delete record for a live key and returns its offset. Fails with
`not_found` for a missing tape or a key that is not live; nothing is appended.

### @@contains(«tape, key»)

Whether the key is live. Fails with `not_found` for a missing tape.

### @@size(«tape»)

The number of live keys.

### @@records(«tape»)

The number of records in the log.

### @@scan(«tape, prefix, after, limit»)

Live keys that start with `prefix` (which may be empty) and sort after
`after` (bytewise; empty means from the start), in ascending key order, at
most `limit` of them, as key and value pairs. `limit` must be 1 to 100, or
the call fails with `invalid`; `prefix` and `after` are not checked as keys.

### @@compact(«tape»)

Rewrites the log as one put per live key, ordered by the offset of that
key's latest put, and returns how many records were dropped.

### @@mark(«tape»)

Returns the current number of records, an offset for @@rewind.

### @@rewind(«tape, offset»)

Truncates the log to its first `offset` records, so every later record is
undone. Fails with `invalid` unless 0 <= offset <= the number of records.

## Errors

`invalid`, `not_found`, `conflict`. Messages are for people; programs should
branch on the kind only.
