## Using {lib} from C

The library is `{lib}.h` and `{lib}.c`, compiled with `main.c`:
`#include "{lib}.h"`, then `{lib}_client *client = {lib}_connect();`. Every
function is `{lib}_name(client, ...)`. Integers are `int64_t`, counts and
offsets included; text is NUL-terminated `const char *`.

Every function returns an `int` status: `{LIB}_OK` (0) on success, else the
kind in upper case, as in `{LIB}_NOT_FOUND`, `{LIB}_CONFLICT` and
`{LIB}_INVALID`. Results come back through pointer parameters after the
inputs; output buffers are the caller's, sized as the header says. The header
shows every signature, type and limit.
