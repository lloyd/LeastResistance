#define _POSIX_C_SOURCE 200809L

#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Money is int64_t cents throughout. */
#define CAP INT64_C(10000000000)
#define MAX_SPLIT 10
#define MAX_BASIS_POINTS 1000
#define BASIS 10000
#define NAME_LEN 16
#define MAX_FIELDS 16
#define BASE "USD"
/* Rates are kept in millionths of a USD per unit. */
#define RATE_ONE INT64_C(1000000)
#define MIN_RATE INT64_C(10000)
#define MAX_RATE INT64_C(100000000)

/* Commands fail by returning one of these messages; NULL means success. */
typedef const char *error;
static const char BAD_COMMAND[] = "bad command";

static void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p) {
        perror("realloc");
        exit(1);
    }
    return p;
}

/* Output is collected and written at the end. */
static char **out_lines;
static size_t nout, capout;

static void emit(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *line = xrealloc(NULL, (size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(line, (size_t)n + 1, fmt, ap);
    va_end(ap);
    if (nout == capout) {
        capout = capout ? capout * 2 : 256;
        out_lines = xrealloc(out_lines, capout * sizeof *out_lines);
    }
    out_lines[nout++] = line;
}

/* Rounds num / den (den > 0) to the nearest integer, ties to even. */
static int64_t round_half_even(int64_t num, int64_t den) {
    /* C division truncates toward zero; shift to floor so the remainder is never negative. */
    int64_t q = num / den, r = num % den;
    if (r < 0) {
        q--;
        r += den;
    }
    if (2 * r > den || (2 * r == den && q % 2 != 0)) q++;
    return q;
}

/* Formats cents into buf, which needs room for 24 bytes. */
static const char *money(char *buf, int64_t cents, bool with_sign) {
    const char *sign = cents < 0 ? "-" : (with_sign && cents > 0 ? "+" : "");
    int64_t abs = cents < 0 ? -cents : cents;
    snprintf(buf, 24, "%s%" PRId64 ".%02" PRId64, sign, abs / 100, abs % 100);
    return buf;
}

static bool digits(const char *s, size_t max_len) {
    size_t n = strlen(s);
    if (n == 0 || n > max_len || (n > 1 && s[0] == '0')) return false;
    for (size_t i = 0; i < n; i++)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

static bool valid_name(const char *s) {
    size_t n = strlen(s);
    if (n == 0 || n > NAME_LEN || s[0] < 'a' || s[0] > 'z') return false;
    for (size_t i = 1; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

static error parse_amount(const char *s, bool allow_zero, int64_t *out) {
    char whole[16];
    const char *dot = strchr(s, '.');
    size_t wlen = dot ? (size_t)(dot - s) : strlen(s);
    if (wlen >= sizeof whole) return BAD_COMMAND;
    memcpy(whole, s, wlen);
    whole[wlen] = '\0';
    if (!digits(whole, 9)) return BAD_COMMAND;
    int64_t cents = strtoll(whole, NULL, 10) * 100;
    if (dot) {
        if (strlen(dot + 1) != 2 || dot[1] < '0' || dot[1] > '9' || dot[2] < '0' || dot[2] > '9') return BAD_COMMAND;
        cents += (dot[1] - '0') * 10 + (dot[2] - '0');
    }
    if (cents > CAP || (cents == 0 && !allow_zero)) return BAD_COMMAND;
    *out = cents;
    return NULL;
}

static error parse_count(const char *s, int64_t *out) {
    if (!digits(s, 9) || strcmp(s, "0") == 0) return BAD_COMMAND;
    *out = strtoll(s, NULL, 10);
    return NULL;
}

static error parse_basis_points(const char *s, int64_t *out) {
    const char *body = s[0] == '-' ? s + 1 : s;
    if (!digits(body, 4) || strcmp(s, "-0") == 0) return BAD_COMMAND;
    int64_t v = strtoll(s, NULL, 10);
    if (v > MAX_BASIS_POINTS || v < -MAX_BASIS_POINTS) return BAD_COMMAND;
    *out = v;
    return NULL;
}

static bool valid_currency(const char *s) {
    if (strlen(s) != 3) return false;
    for (int i = 0; i < 3; i++)
        if (s[i] < 'A' || s[i] > 'Z') return false;
    return true;
}

static error parse_rate(const char *s, int64_t *out) {
    char whole[8];
    const char *dot = strchr(s, '.');
    size_t wlen = dot ? (size_t)(dot - s) : strlen(s);
    if (wlen >= sizeof whole) return BAD_COMMAND;
    memcpy(whole, s, wlen);
    whole[wlen] = '\0';
    if (!digits(whole, 3)) return BAD_COMMAND;
    int64_t rate = strtoll(whole, NULL, 10) * RATE_ONE;
    if (dot) {
        size_t flen = strlen(dot + 1);
        if (flen < 1 || flen > 6) return BAD_COMMAND;
        int64_t scale = RATE_ONE;
        for (size_t i = 1; i <= flen; i++) {
            if (dot[i] < '0' || dot[i] > '9') return BAD_COMMAND;
            scale /= 10;
            rate += (dot[i] - '0') * scale;
        }
    }
    if (rate < MIN_RATE || rate > MAX_RATE) return BAD_COMMAND;
    *out = rate;
    return NULL;
}

struct entry {
    int line;
    const char *kind;
    int64_t cents;
};

struct account {
    char name[NAME_LEN + 1];
    char currency[4];
    int64_t limit, balance, held;
    int holds;
    bool frozen;
    struct entry *history;
    size_t nhistory, caphistory;
};

/* Holds live in an array indexed by id - 1; a dropped hold stays as a tombstone. */
struct hold {
    char account[NAME_LEN + 1];
    /* An account's currency never changes, so its holds can carry a copy. */
    char currency[4];
    int64_t cents;
    bool live;
};

static struct account **accounts;
static size_t naccounts, capaccounts;
static struct hold *holds;
static size_t nholds, capholds;

struct rate {
    char currency[4];
    int64_t millionths;
};

static struct rate *rates;
static size_t nrates, caprates;

static struct rate *find_rate(const char *currency) {
    for (size_t i = 0; i < nrates; i++)
        if (strcmp(rates[i].currency, currency) == 0) return &rates[i];
    return NULL;
}

static void set_rate(const char *currency, int64_t millionths) {
    struct rate *r = find_rate(currency);
    if (!r) {
        if (nrates == caprates) {
            caprates = caprates ? caprates * 2 : 8;
            rates = xrealloc(rates, caprates * sizeof *rates);
        }
        r = &rates[nrates++];
        snprintf(r->currency, sizeof r->currency, "%s", currency);
    }
    r->millionths = millionths;
}

/* Converts cents between currencies at the current rates; both must have one. */
static int64_t convert(int64_t cents, const char *from, const char *to) {
    if (strcmp(from, to) == 0) return cents;
    /* At most 10^10 cents times 10^8 millionths: inside int64_t, though not inside a double. */
    return round_half_even(cents * find_rate(from)->millionths, find_rate(to)->millionths);
}

/* What lines about an account end with: its currency, unless that is the base. */
static const char *suffix(const struct account *a, char *buf) {
    if (strcmp(a->currency, BASE) == 0) return "";
    snprintf(buf, 5, " %s", a->currency);
    return buf;
}

static int64_t total_in(const char *currency);

static struct account *find_account(const char *name) {
    for (size_t i = 0; i < naccounts; i++)
        if (strcmp(accounts[i]->name, name) == 0) return accounts[i];
    return NULL;
}

static error lookup(const char *name, struct account **out) {
    *out = find_account(name);
    return *out ? NULL : "unknown account";
}

static void remove_account(struct account *a) {
    for (size_t i = 0; i < naccounts; i++) {
        if (accounts[i] == a) {
            accounts[i] = accounts[--naccounts];
            break;
        }
    }
    free(a->history);
    free(a);
}

static int64_t available(const struct account *a) { return a->balance - a->held; }

static error check_active(const struct account *a) { return a->frozen ? "account frozen" : NULL; }

static error check_debit(const struct account *a, int64_t cents) {
    return available(a) - cents < -a->limit ? "insufficient funds" : NULL;
}

static error check_credit(const struct account *a, int64_t cents) {
    return a->balance + cents > CAP ? "limit exceeded" : NULL;
}

static void post(struct account *a, int line, const char *kind, int64_t cents) {
    a->balance += cents;
    if (a->nhistory == a->caphistory) {
        a->caphistory = a->caphistory ? a->caphistory * 2 : 8;
        a->history = xrealloc(a->history, a->caphistory * sizeof *a->history);
    }
    a->history[a->nhistory++] = (struct entry){line, kind, cents};
}

static int compare_accounts(const void *x, const void *y) {
    return strcmp((*(struct account *const *)x)->name, (*(struct account *const *)y)->name);
}

static void sort_accounts(void) {
    if (naccounts > 1) qsort(accounts, naccounts, sizeof(struct account *), compare_accounts);
}

/* Parses an account-name argument and looks it up. */
static error named(const char *arg, struct account **out) {
    if (!valid_name(arg)) return BAD_COMMAND;
    return lookup(arg, out);
}

static error cmd_open(int line, char **args, int n) {
    (void)line;
    int64_t limit = 0;
    const char *currency = BASE;
    error err;
    if (n < 1 || n > 3 || !valid_name(args[0])) return BAD_COMMAND;
    int rest = 1;
    if (n > 1 && valid_currency(args[1])) currency = args[rest++];
    if (n - rest > 1) return BAD_COMMAND;
    if (n - rest == 1 && (err = parse_amount(args[rest], true, &limit))) return err;
    if (find_account(args[0])) return "account exists";
    if (!find_rate(currency)) return "unknown currency";
    struct account *a = xrealloc(NULL, sizeof *a);
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", args[0]);
    snprintf(a->currency, sizeof a->currency, "%s", currency);
    a->limit = limit;
    if (naccounts == capaccounts) {
        capaccounts = capaccounts ? capaccounts * 2 : 16;
        accounts = xrealloc(accounts, capaccounts * sizeof(struct account *));
    }
    accounts[naccounts++] = a;
    return NULL;
}

static error cmd_close(int line, char **args, int n) {
    (void)line;
    struct account *a;
    error err;
    if (n != 1) return BAD_COMMAND;
    if ((err = named(args[0], &a))) return err;
    if (a->balance != 0) return "balance not zero";
    if (a->holds > 0) return "holds pending";
    remove_account(a);
    return NULL;
}

/* The shared "A X" shape: a known, active account and a positive amount. */
static error active_with_amount(char **args, int n, struct account **a, int64_t *cents) {
    error err;
    if (n != 2 || !valid_name(args[0])) return BAD_COMMAND;
    if ((err = parse_amount(args[1], false, cents))) return err;
    if ((err = lookup(args[0], a))) return err;
    return check_active(*a);
}

static error cmd_deposit(int line, char **args, int n) {
    struct account *a;
    int64_t cents;
    error err;
    if ((err = active_with_amount(args, n, &a, &cents)) || (err = check_credit(a, cents))) return err;
    post(a, line, "deposit", cents);
    return NULL;
}

static error cmd_withdraw(int line, char **args, int n) {
    struct account *a;
    int64_t cents;
    error err;
    if ((err = active_with_amount(args, n, &a, &cents)) || (err = check_debit(a, cents))) return err;
    post(a, line, "withdraw", -cents);
    return NULL;
}

static error cmd_transfer(int line, char **args, int n) {
    struct account *src, *dst;
    int64_t cents;
    error err;
    if (n != 3 || !valid_name(args[0]) || !valid_name(args[1])) return BAD_COMMAND;
    if ((err = parse_amount(args[2], false, &cents))) return err;
    if ((err = lookup(args[0], &src)) || (err = lookup(args[1], &dst))) return err;
    if (src == dst) return "same account";
    if ((err = check_active(src)) || (err = check_active(dst))) return err;
    if ((err = check_debit(src, cents))) return err;
    int64_t received = convert(cents, src->currency, dst->currency);
    if (received == 0) return "amount too small";
    if ((err = check_credit(dst, received))) return err;
    post(src, line, "transfer", -cents);
    post(dst, line, "transfer", received);
    return NULL;
}

static error cmd_split(int line, char **args, int n) {
    struct account *src, *targets[MAX_SPLIT];
    int64_t cents, shares[MAX_SPLIT];
    error err;
    if (n < 3 || n > MAX_SPLIT + 2 || !valid_name(args[0])) return BAD_COMMAND;
    if ((err = parse_amount(args[1], false, &cents))) return err;
    int k = n - 2;
    char **names = args + 2;
    for (int i = 0; i < k; i++)
        if (!valid_name(names[i])) return BAD_COMMAND;
    if ((err = lookup(args[0], &src))) return err;
    for (int i = 0; i < k; i++)
        if ((err = lookup(names[i], &targets[i]))) return err;
    for (int i = 0; i < k; i++)
        if (targets[i] == src) return "same account";
    for (int i = 0; i < k; i++)
        for (int j = 0; j < i; j++)
            if (targets[i] == targets[j]) return "duplicate account";
    if ((err = check_active(src))) return err;
    for (int i = 0; i < k; i++)
        if ((err = check_active(targets[i]))) return err;
    if ((err = check_debit(src, cents))) return err;
    for (int i = 0; i < k; i++) {
        shares[i] = convert(cents / k + (i < cents % k ? 1 : 0), src->currency, targets[i]->currency);
        if (shares[i] == 0) return "amount too small";
    }
    for (int i = 0; i < k; i++)
        if ((err = check_credit(targets[i], shares[i]))) return err;
    post(src, line, "split", -cents);
    for (int i = 0; i < k; i++) post(targets[i], line, "split", shares[i]);
    return NULL;
}

static error add_interest(int line, struct account *a, int64_t basis_points) {
    char buf[24], cur[5];
    int64_t delta = round_half_even(a->balance * basis_points, BASIS);
    int64_t next = a->balance + delta;
    if (next > CAP || next < -CAP) return "limit exceeded";
    if (delta != 0) post(a, line, "interest", delta);
    emit("interest %s %s%s", a->name, money(buf, delta, true), suffix(a, cur));
    return NULL;
}

static error cmd_interest(int line, char **args, int n) {
    struct account *a;
    int64_t basis_points;
    error err;
    if (n != 2 || !valid_name(args[0])) return BAD_COMMAND;
    if ((err = parse_basis_points(args[1], &basis_points))) return err;
    if ((err = lookup(args[0], &a)) || (err = check_active(a))) return err;
    return add_interest(line, a, basis_points);
}

static error cmd_accrue(int line, char **args, int n) {
    int64_t basis_points;
    error err;
    if (n != 1) return BAD_COMMAND;
    if ((err = parse_basis_points(args[0], &basis_points))) return err;
    sort_accounts();
    for (size_t i = 0; i < naccounts; i++) {
        /* An account whose balance would leave the range is skipped, not an error. */
        if (!accounts[i]->frozen) (void)add_interest(line, accounts[i], basis_points);
    }
    return NULL;
}

static error cmd_hold(int line, char **args, int n) {
    (void)line;
    struct account *a;
    int64_t cents;
    error err;
    if ((err = active_with_amount(args, n, &a, &cents)) || (err = check_debit(a, cents))) return err;
    a->held += cents;
    a->holds++;
    if (nholds == capholds) {
        capholds = capholds ? capholds * 2 : 16;
        holds = xrealloc(holds, capholds * sizeof *holds);
    }
    struct hold *h = &holds[nholds++];
    snprintf(h->account, sizeof h->account, "%s", a->name);
    snprintf(h->currency, sizeof h->currency, "%s", a->currency);
    h->cents = cents;
    h->live = true;
    emit("hold %zu", nholds);
    return NULL;
}

static error find_hold(char **args, int n, struct hold **out) {
    int64_t id;
    error err;
    if (n != 1) return BAD_COMMAND;
    if ((err = parse_count(args[0], &id))) return err;
    if ((size_t)id > nholds || !holds[id - 1].live) return "unknown hold";
    *out = &holds[id - 1];
    return NULL;
}

static void drop_hold(struct hold *h) {
    struct account *a = find_account(h->account);
    a->held -= h->cents;
    a->holds--;
    h->live = false;
}

static error cmd_release(int line, char **args, int n) {
    (void)line;
    struct hold *h;
    error err = find_hold(args, n, &h);
    if (err) return err;
    drop_hold(h);
    return NULL;
}

static error cmd_capture(int line, char **args, int n) {
    struct hold *h;
    error err = find_hold(args, n, &h);
    if (err) return err;
    struct account *a = find_account(h->account);
    if ((err = check_active(a))) return err;
    if (a->balance - h->cents < -CAP) return "limit exceeded";
    drop_hold(h);
    post(a, line, "capture", -h->cents);
    return NULL;
}

static error cmd_limit(int line, char **args, int n) {
    (void)line;
    struct account *a;
    int64_t limit;
    error err;
    if (n != 2 || !valid_name(args[0])) return BAD_COMMAND;
    if ((err = parse_amount(args[1], true, &limit)) || (err = lookup(args[0], &a))) return err;
    a->limit = limit;
    return NULL;
}

static error cmd_rename(int line, char **args, int n) {
    (void)line;
    struct account *a;
    error err;
    if (n != 2 || !valid_name(args[0]) || !valid_name(args[1])) return BAD_COMMAND;
    if ((err = lookup(args[0], &a))) return err;
    if (find_account(args[1])) return "account exists";
    /* Holds name their account, so they must follow it. */
    for (size_t i = 0; i < nholds; i++)
        if (holds[i].live && strcmp(holds[i].account, a->name) == 0)
            snprintf(holds[i].account, sizeof holds[i].account, "%s", args[1]);
    snprintf(a->name, sizeof a->name, "%s", args[1]);
    return NULL;
}

static error set_frozen(char **args, int n, bool frozen) {
    struct account *a;
    error err;
    if (n != 1) return BAD_COMMAND;
    if ((err = named(args[0], &a))) return err;
    a->frozen = frozen;
    return NULL;
}

static error cmd_freeze(int line, char **args, int n) {
    (void)line;
    return set_frozen(args, n, true);
}

static error cmd_unfreeze(int line, char **args, int n) {
    (void)line;
    return set_frozen(args, n, false);
}

static error cmd_show(int line, char **args, int n) {
    (void)line;
    struct account *a;
    char b1[24], b2[24], b3[24], cur[5];
    error err;
    if (n != 1) return BAD_COMMAND;
    if ((err = named(args[0], &a))) return err;
    emit("%s balance=%s available=%s limit=%s holds=%d%s%s", a->name, money(b1, a->balance, false),
         money(b2, available(a), false), money(b3, a->limit, false), a->holds, a->frozen ? " frozen" : "",
         suffix(a, cur));
    return NULL;
}

static error cmd_holds(int line, char **args, int n) {
    (void)line;
    struct account *a;
    char buf[24], cur[5];
    error err;
    bool any = false;
    if (n != 1) return BAD_COMMAND;
    if ((err = named(args[0], &a))) return err;
    for (size_t i = 0; i < nholds; i++) {
        if (!holds[i].live || strcmp(holds[i].account, a->name) != 0) continue;
        any = true;
        emit("%s hold %zu %s%s", a->name, i + 1, money(buf, holds[i].cents, false), suffix(a, cur));
    }
    if (!any) emit("%s no holds", a->name);
    return NULL;
}

static error cmd_history(int line, char **args, int n) {
    (void)line;
    struct account *a;
    int64_t count;
    char buf[24], cur[5];
    error err;
    if (n != 2 || !valid_name(args[0])) return BAD_COMMAND;
    if ((err = parse_count(args[1], &count)) || (err = lookup(args[0], &a))) return err;
    if (a->nhistory == 0) emit("%s no history", a->name);
    for (size_t i = a->nhistory; i > 0 && (int64_t)(a->nhistory - i) < count; i--) {
        const struct entry *e = &a->history[i - 1];
        emit("%s %d %s %s%s", a->name, e->line, e->kind, money(buf, e->cents, true), suffix(a, cur));
    }
    return NULL;
}

static int compare_ranked(const void *x, const void *y) {
    const struct account *a = *(struct account *const *)x, *b = *(struct account *const *)y;
    int64_t va = convert(a->balance, a->currency, BASE), vb = convert(b->balance, b->currency, BASE);
    if (va != vb) return va < vb ? 1 : -1;
    return strcmp(a->name, b->name);
}

static error cmd_top(int line, char **args, int n) {
    (void)line;
    int64_t count;
    char buf[24], cur[5];
    error err;
    if (n != 1) return BAD_COMMAND;
    if ((err = parse_count(args[0], &count))) return err;
    if (naccounts > 1) qsort(accounts, naccounts, sizeof(struct account *), compare_ranked);
    for (size_t i = 0; i < naccounts && (int64_t)i < count; i++)
        emit("top %zu %s %s%s", i + 1, accounts[i]->name, money(buf, accounts[i]->balance, false),
             suffix(accounts[i], cur));
    return NULL;
}

static error cmd_rate(int line, char **args, int n) {
    (void)line;
    int64_t rate;
    error err;
    if (n != 2 || !valid_currency(args[0])) return BAD_COMMAND;
    if ((err = parse_rate(args[1], &rate))) return err;
    if (strcmp(args[0], BASE) == 0) return "base currency";
    set_rate(args[0], rate);
    return NULL;
}

static int64_t total_in(const char *currency) {
    int64_t total = 0;
    for (size_t i = 0; i < naccounts; i++) total += convert(accounts[i]->balance, accounts[i]->currency, currency);
    return total;
}

static error cmd_report(int line, char **args, int n) {
    (void)line;
    char buf[24];
    if (n != 1 || !valid_currency(args[0])) return BAD_COMMAND;
    if (!find_rate(args[0])) return "unknown currency";
    emit("report %s %s", args[0], money(buf, total_in(args[0]), false));
    return NULL;
}

struct command {
    const char *name;
    error (*run)(int line, char **args, int n);
};

static const struct command COMMANDS[] = {
    {"open", cmd_open},         {"close", cmd_close},       {"deposit", cmd_deposit},   {"withdraw", cmd_withdraw},
    {"transfer", cmd_transfer}, {"split", cmd_split},       {"interest", cmd_interest}, {"accrue", cmd_accrue},
    {"hold", cmd_hold},         {"release", cmd_release},   {"capture", cmd_capture},   {"limit", cmd_limit},
    {"rename", cmd_rename},     {"freeze", cmd_freeze},     {"unfreeze", cmd_unfreeze}, {"show", cmd_show},
    {"holds", cmd_holds},       {"history", cmd_history},   {"top", cmd_top},       {"rate", cmd_rate},
    {"report", cmd_report},
};

static void run(int line, char *text) {
    char *fields[MAX_FIELDS + 1];
    int n = 0;
    for (char *tok = strtok(text, " \t"); tok; tok = strtok(NULL, " \t")) {
        /* More fields than any command takes is a bad command; keep one extra to tell. */
        if (n <= MAX_FIELDS) fields[n++] = tok;
    }
    if (n == 0 || fields[0][0] == '#') return;
    error err = BAD_COMMAND;
    for (size_t i = 0; i < sizeof COMMANDS / sizeof COMMANDS[0]; i++) {
        if (strcmp(COMMANDS[i].name, fields[0]) == 0) {
            err = COMMANDS[i].run(line, fields + 1, n - 1);
            break;
        }
    }
    if (err) emit("error %d: %s", line, err);
}

static void finish(void) {
    char buf[24], cur[5];
    int64_t total = total_in(BASE), held = 0;
    size_t count = 0;
    sort_accounts();
    for (size_t i = 0; i < naccounts; i++)
        emit("%s %s%s", accounts[i]->name, money(buf, accounts[i]->balance, false), suffix(accounts[i], cur));
    for (size_t i = 0; i < nholds; i++) {
        if (!holds[i].live) continue;
        held += convert(holds[i].cents, holds[i].currency, BASE);
        count++;
    }
    emit("holds %zu %s", count, money(buf, held, false));
    emit("total %s", money(buf, total, false));
}

int main(void) {
    set_rate(BASE, RATE_ONE);
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    int number = 0;
    while ((len = getline(&line, &cap, stdin)) >= 0) {
        number++;
        if (len > 0 && line[len - 1] == '\n') line[len - 1] = '\0';
        run(number, line);
    }
    free(line);
    finish();
    for (size_t i = 0; i < nout; i++) {
        fputs(out_lines[i], stdout);
        fputc('\n', stdout);
    }
    return 0;
}
