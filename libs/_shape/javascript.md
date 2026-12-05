## Using {lib} from JavaScript

The library is `{lib}.js` beside `main.js`: `const {lib} = require("./{lib}");`,
then `const client = {lib}.connect();`. Functions are methods in camelCase:
`client.name(...)`. Integers are plain numbers.

A failure throws: kind `not_found` throws `{lib}.NotFound`, `conflict`
throws `{lib}.Conflict`, `invalid` throws `{lib}.Invalid`, and so on for
every kind, in CamelCase; all extend `{lib}.LibError` and carry the kind in
`code` (`"not_found"`). A function with no result returns `undefined`. Pairs
are two-element arrays; lists are arrays. The source of `{lib}.js` shows
every signature.
