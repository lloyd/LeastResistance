## Using {lib} from Lua

The library is `{lib}.lua` beside `main.lua`: `local {lib} = require("{lib}")`,
then `local client = {lib}.connect()`. Functions are methods:
`client:name(...)`. Integers are Lua integers.

A failure returns `nil` and a message that starts with its kind and a colon,
as in `nil, "not_found: no tape x"`; nothing is raised. A function with no
result returns `true` on success. Pairs are two-element sequences `{k, v}`;
lists are sequences. The source of `{lib}.lua` shows every signature.
