## Using {lib} from Go

The library is the package in `{lib}/`, imported as `"lr/{lib}"`. Call
`client := {lib}.Connect()`. Functions are methods in CamelCase:
`client.Name(...)`. Integers are `int64`, counts and offsets included.

Every function that can fail returns its result and an `error` (only an
`error` when there is no result). Each kind has a sentinel: `not_found` is
`{lib}.ErrNotFound`, `conflict` is `{lib}.ErrConflict`, `invalid` is
`{lib}.ErrInvalid`, and so on; test with `errors.Is`. Pairs are structs and
lists are slices, as the source of `{lib}/{lib}.go` declares.
