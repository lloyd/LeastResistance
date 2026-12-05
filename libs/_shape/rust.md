## Using {lib} from Rust

The library is the module `src/{lib}.rs`: declare it with `mod {lib};` in
`src/main.rs`, then `let mut client = {lib}::connect();`. Functions are
methods: `client.name(...)`, taking `&mut self`. Integers are `i64`, counts
and offsets included; text arguments are `&str`.

Every function that can fail returns `Result<T, {lib}::Error>`. `Error` is an
enum with one variant per kind, holding a message: `not_found` is
`Error::NotFound(String)`, `conflict` is `Error::Conflict(String)`, `invalid`
is `Error::Invalid(String)`, and so on, in CamelCase. A function with no
result returns `Result<(), Error>`. Pairs are tuples; lists are `Vec`s. The
source of `src/{lib}.rs` shows every signature.
