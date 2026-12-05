## Using {lib} from Python

The library is `{lib}.py` beside `main.py`: `import {lib}`, then
`client = {lib}.connect()`. Functions are methods: `client.name(...)`.

A failure raises an exception: kind `not_found` raises `{lib}.NotFound`,
`conflict` raises `{lib}.Conflict`, `invalid` raises `{lib}.Invalid`, and
so on for every kind, in CamelCase; all derive from `{lib}.Error` and carry
the kind in `kind` (`"not_found"`). A function
with no result returns `None`. Pairs are tuples; lists are lists. The source
of `{lib}.py` shows every signature.
