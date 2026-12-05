#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP (1 << 21)

/* Every input byte is output at most once, except an empty lone field: "\n"
 * becomes "\"\"\n". */
static char s[CAP], out[3 * CAP], field[CAP];
static size_t n;

/* Output is buffered until the whole document parses, so an error can still
 * replace it. */
static _Noreturn void fail(size_t at, const char *msg) {
    size_t line = 1, last = 0;
    for (size_t k = 0; k < at; k++)
        if (s[k] == '\n') line++, last = k + 1;
    printf("error at line %zu, column %zu: %s\n", line, at - last + 1, msg);
    exit(0);
}

int main(void) {
    n = fread(s, 1, CAP - 1, stdin);
    size_t i = 0, olen = 0, width = 0;
    while (i < n) {
        size_t start = i, count = 0, flen = 0;
        for (;;) {
            flen = 0;
            if (s[i] == '"') {
                size_t q = i++;
                for (;;) {
                    if (i >= n) fail(q, "unterminated quoted field");
                    if (s[i] != '"') {
                        field[flen++] = s[i++];
                    } else if (s[i + 1] == '"') {
                        field[flen++] = '"';
                        i += 2;
                    } else {
                        i++;
                        break;
                    }
                }
                if (s[i] != ',' && s[i] != '\n' && !(s[i] == '\r' && s[i + 1] == '\n'))
                    fail(i, "expected comma or line break after closing quote");
            } else {
                while (!strchr(",\n\r\"", s[i])) field[flen++] = s[i++];
                if (s[i] == '"') fail(i, "quote in unquoted field");
                if (s[i] == '\r' && s[i + 1] != '\n') fail(i, "bare CR");
            }
            if (count++) out[olen++] = ',';
            if (memchr(field, ',', flen) || memchr(field, '"', flen) || memchr(field, '\r', flen) ||
                memchr(field, '\n', flen)) {
                out[olen++] = '"';
                for (size_t k = 0; k < flen; k++) {
                    if (field[k] == '"') out[olen++] = '"';
                    out[olen++] = field[k];
                }
                out[olen++] = '"';
            } else {
                memcpy(out + olen, field, flen);
                olen += flen;
            }
            if (s[i++] != ',') {
                if (s[i - 1] == '\r') i++;
                break;
            }
        }
        if (count == 1 && flen == 0) {
            out[olen++] = '"';
            out[olen++] = '"';
        }
        if (!width) {
            width = count;
        } else if (count != width) {
            char msg[64];
            snprintf(msg, sizeof msg, "expected %zu fields, found %zu", width, count);
            fail(start, msg);
        }
        out[olen++] = '\n';
    }
    fwrite(out, 1, olen, stdout);
    return 0;
}
