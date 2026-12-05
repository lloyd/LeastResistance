#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP (1 << 21)

enum { LITERAL, NUMBER, STRING, ARRAY, OBJECT };

/* Strings and number digits live in the arena; children form a linked list.
 * A number is an optional minus sign, arena digits, then `zeros` zeros. */
typedef struct {
    int kind, first, next;
    bool neg;
    size_t off, len, zeros, koff, klen;
    const char *lit;
} Node;

static unsigned char s[CAP];
static char arena[CAP];
static size_t n, pos, used;
static Node *nodes;
static size_t count, cap;

static _Noreturn void fail(size_t at, const char *msg) {
    printf("error at offset %zu: %s\n", at, msg);
    exit(0);
}

static _Noreturn void unexpected(size_t at) { fail(at, at >= n ? "unexpected end of input" : "unexpected character"); }

static int new_node(int kind) {
    if (count == cap) {
        cap = cap ? 2 * cap : 1024;
        Node *grown = realloc(nodes, cap * sizeof *grown);
        if (!grown) exit(1);
        nodes = grown;
    }
    nodes[count] = (Node){.kind = kind, .first = -1, .next = -1};
    return (int)count++;
}

static void skip_ws(void) {
    while (pos < n && s[pos] && strchr(" \t\n\r", s[pos])) pos++;
}

static void expect(unsigned char c) {
    if (pos >= n || s[pos] != c) unexpected(pos);
    pos++;
}

/* The code unit of a well-formed \u escape at i, or -1. */
static long hex4(size_t i) {
    if (i + 6 > n || s[i] != '\\' || s[i + 1] != 'u') return -1;
    for (size_t k = i + 2; k < i + 6; k++)
        if (!isxdigit(s[k])) return -1;
    char h[5] = {(char)s[i + 2], (char)s[i + 3], (char)s[i + 4], (char)s[i + 5], 0};
    return strtol(h, NULL, 16);
}

static void put_utf8(long cp) {
    if (cp < 0x80) {
        arena[used++] = (char)cp;
    } else if (cp < 0x800) {
        arena[used++] = (char)(0xc0 | (cp >> 6));
        arena[used++] = (char)(0x80 | (cp & 63));
    } else if (cp < 0x10000) {
        arena[used++] = (char)(0xe0 | (cp >> 12));
        arena[used++] = (char)(0x80 | ((cp >> 6) & 63));
        arena[used++] = (char)(0x80 | (cp & 63));
    } else {
        arena[used++] = (char)(0xf0 | (cp >> 18));
        arena[used++] = (char)(0x80 | ((cp >> 12) & 63));
        arena[used++] = (char)(0x80 | ((cp >> 6) & 63));
        arena[used++] = (char)(0x80 | (cp & 63));
    }
}

/* Decodes the string at pos into the arena. Decoded text is never longer
 * than its source, so the arena cannot overflow. */
static void string(size_t *off, size_t *len) {
    static const char simple_from[] = "\"\\/bfnrt", simple_to[] = "\"\\/\b\f\n\r\t";
    *off = used;
    pos++;
    for (;;) {
        if (pos >= n) unexpected(pos);
        unsigned char c = s[pos];
        if (c == '"') break;
        if (c < 0x20) fail(pos, "control character in string");
        if (c != '\\') {
            arena[used++] = (char)c;
            pos++;
            continue;
        }
        const char *e = pos + 1 < n && s[pos + 1] ? strchr(simple_from, s[pos + 1]) : NULL;
        if (e) {
            arena[used++] = simple_to[e - simple_from];
            pos += 2;
            continue;
        }
        long u = hex4(pos);
        if (u < 0) fail(pos, "invalid escape");
        if (u >= 0xd800 && u <= 0xdfff) {
            long lo = hex4(pos + 6);
            if (u >= 0xdc00 || lo < 0xdc00 || lo > 0xdfff) fail(pos, "invalid surrogate");
            u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
            pos += 6;
        }
        put_utf8(u);
        pos += 6;
    }
    pos++;
    *len = used - *off;
}

static size_t digits(void) {
    size_t start = pos;
    while (pos < n && isdigit(s[pos])) arena[used++] = (char)s[pos++];
    if (pos == start) unexpected(pos);
    return pos - start;
}

/* The value is mantissa * 10^exp; it is checked as a decimal string. */
static void number(int v) {
    size_t start = pos, off = used;
    long long exp = 0;
    bool neg = s[pos] == '-';
    pos += neg;
    if (pos < n && s[pos] == '0') arena[used++] = (char)s[pos++];
    else digits();
    if (pos < n && s[pos] == '.') {
        pos++;
        exp -= (long long)digits();
    }
    if (pos < n && (s[pos] == 'e' || s[pos] == 'E')) {
        pos++;
        bool eneg = s[pos] == '-';
        if (s[pos] == '+' || s[pos] == '-') pos++;
        size_t mark = used, k = digits();
        long long e = 0;
        for (size_t j = mark; j < mark + k; j++) e = e * 10 + (arena[j] - '0');
        used = mark;
        exp += eneg ? -e : e;
    }
    while (off < used && arena[off] == '0') off++;
    size_t end = used;
    while (end > off && arena[end - 1] == '0') end--, exp++;
    Node *node = &nodes[v];
    node->kind = NUMBER;
    if (off == end) {
        node->lit = "0";
        node->kind = LITERAL;
        return;
    }
    if (exp < 0) fail(start, "number is not an integer");
    size_t len = end - off;
    if ((long long)len + exp > 19) fail(start, "number out of range");
    if (len + (size_t)exp == 19) {
        char text[20];
        memcpy(text, arena + off, len);
        memset(text + len, '0', (size_t)exp);
        text[19] = '\0';
        if (strcmp(text, neg ? "9223372036854775808" : "9223372036854775807") > 0) fail(start, "number out of range");
    }
    node->neg = neg;
    node->off = off;
    node->len = len;
    node->zeros = (size_t)exp;
}

static int value(void) {
    skip_ws();
    unsigned char c = pos < n ? s[pos] : 0;
    int v = new_node(LITERAL), last = -1;
    if (c == '{' || c == '[') {
        nodes[v].kind = c == '{' ? OBJECT : ARRAY;
        unsigned char close = c == '{' ? '}' : ']';
        pos++;
        skip_ws();
        if (pos < n && s[pos] == close) {
            pos++;
            return v;
        }
        for (;;) {
            size_t koff = 0, klen = 0;
            if (c == '{') {
                skip_ws();
                size_t at = pos;
                if (pos >= n || s[pos] != '"') unexpected(pos);
                string(&koff, &klen);
                for (int m = nodes[v].first; m >= 0; m = nodes[m].next)
                    if (nodes[m].klen == klen && !memcmp(arena + nodes[m].koff, arena + koff, klen))
                        fail(at, "duplicate key");
                skip_ws();
                expect(':');
            }
            int child = value();
            nodes[child].koff = koff;
            nodes[child].klen = klen;
            if (last < 0) nodes[v].first = child;
            else nodes[last].next = child;
            last = child;
            skip_ws();
            if (pos < n && s[pos] == close) {
                pos++;
                return v;
            }
            expect(',');
        }
    }
    if (c == '"') {
        nodes[v].kind = STRING;
        string(&nodes[v].off, &nodes[v].len);
        return v;
    }
    if (c == '-' || isdigit(c)) {
        number(v);
        return v;
    }
    static const char *const words[] = {"true", "false", "null"};
    for (int w = 0; w < 3; w++) {
        if (c != (unsigned char)words[w][0]) continue;
        for (const char *p = words[w]; *p; p++) expect((unsigned char)*p);
        nodes[v].lit = words[w];
        return v;
    }
    unexpected(pos);
}

static void print_string(size_t off, size_t len) {
    putchar('"');
    for (size_t i = off; i < off + len;) {
        unsigned char b = (unsigned char)arena[i++];
        long cp = b;
        int extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0x80 ? 1 : 0;
        if (extra) cp = b & (0x3f >> extra);
        for (int k = 0; k < extra; k++) cp = (cp << 6) | ((unsigned char)arena[i++] & 63);
        const char *esc = cp == '"' ? "\\\"" : cp == '\\' ? "\\\\" : cp == '\b' ? "\\b" : cp == '\f' ? "\\f"
                        : cp == '\n' ? "\\n" : cp == '\r' ? "\\r" : cp == '\t' ? "\\t" : NULL;
        if (esc) {
            fputs(esc, stdout);
        } else if (cp >= 0x20 && cp < 0x7f) {
            putchar((int)cp);
        } else if (cp < 0x10000) {
            printf("\\u%04lx", cp);
        } else {
            cp -= 0x10000;
            printf("\\u%04lx\\u%04lx", 0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff));
        }
    }
    putchar('"');
}

static int by_key(const void *a, const void *b) {
    const Node *x = &nodes[*(const int *)a], *y = &nodes[*(const int *)b];
    int c = memcmp(arena + x->koff, arena + y->koff, x->klen < y->klen ? x->klen : y->klen);
    return c ? c : (x->klen > y->klen) - (x->klen < y->klen);
}

static void print(int v) {
    const Node *node = &nodes[v];
    if (node->kind == LITERAL) {
        fputs(node->lit, stdout);
    } else if (node->kind == NUMBER) {
        printf("%s%.*s", node->neg ? "-" : "", (int)node->len, arena + node->off);
        for (size_t k = 0; k < node->zeros; k++) putchar('0');
    } else if (node->kind == STRING) {
        print_string(node->off, node->len);
    } else {
        size_t m = 0;
        for (int c = node->first; c >= 0; c = nodes[c].next) m++;
        int *kids = malloc((m + 1) * sizeof *kids);
        if (!kids) exit(1);
        m = 0;
        for (int c = node->first; c >= 0; c = nodes[c].next) kids[m++] = c;
        bool obj = node->kind == OBJECT;
        if (obj) qsort(kids, m, sizeof *kids, by_key);
        putchar(obj ? '{' : '[');
        for (size_t k = 0; k < m; k++) {
            if (k) putchar(',');
            if (obj) {
                print_string(nodes[kids[k]].koff, nodes[kids[k]].klen);
                putchar(':');
            }
            print(kids[k]);
        }
        putchar(obj ? '}' : ']');
        free(kids);
    }
}

int main(void) {
    n = fread(s, 1, CAP - 2, stdin);
    int root = value();
    skip_ws();
    if (pos < n) unexpected(pos);
    print(root);
    putchar('\n');
    free(nodes);
    return 0;
}
