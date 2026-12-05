## Using {lib} from C++

The library is the header `{lib}.hpp`: `#include "{lib}.hpp"`, then
`auto client = {lib}::connect();`. Functions are methods:
`client.name(...)`. Integers are `std::int64_t`, counts and offsets included;
text is `std::string`.

A failure throws: kind `not_found` throws `{lib}::NotFound`, `conflict`
throws `{lib}::Conflict`, `invalid` throws `{lib}::Invalid`, and so on, in
CamelCase; all derive from `{lib}::Error`, which derives from
`std::runtime_error`. Pairs are `std::pair`s; lists are `std::vector`s. The
header shows every signature.
