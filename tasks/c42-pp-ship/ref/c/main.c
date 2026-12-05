#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

#define MAX_KEYS 1024
#define WORD 128

typedef struct {
    char key[WORD];
    char address[PARCELPOST_TEXT_MAX];
} binding;

static binding keys[MAX_KEYS];
static int nkeys;

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static const char *lookup(const char *key) {
    for (int i = 0; i < nkeys; i++)
        if (strcmp(keys[i].key, key) == 0) return keys[i].address;
    return NULL;
}

static void unbind(const char *key) {
    for (int i = 0; i < nkeys; i++)
        if (strcmp(keys[i].key, key) == 0) keys[i] = keys[--nkeys];
}

static const char *why(int st) {
    switch (st) {
    case PARCELPOST_BAD_ADDRESS:
        return "bad route";
    case PARCELPOST_UNAVAILABLE:
        return "carrier down";
    case PARCELPOST_INSUFFICIENT:
        return "insufficient funds";
    default:
        return "no service";
    }
}

/* Runs one order and prints its result after the "order N: " prefix. */
static void order(parcelpost_client *c, const char *account, char f[][WORD]) {
    const char *from = lookup(f[1]), *to = lookup(f[2]);
    if (!from || !to) {
        puts("unknown address");
        return;
    }
    int64_t weight = strtoll(f[3], NULL, 10), length = strtoll(f[4], NULL, 10);
    int64_t width = strtoll(f[5], NULL, 10), height = strtoll(f[6], NULL, 10);
    const char *carrier = f[7], *service = f[8];
    char p[PARCELPOST_TEXT_MAX], q[PARCELPOST_TEXT_MAX], label[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_create_parcel(c, «account, weight, length, width, height», p);
    if (st == PARCELPOST_INVALID) {
        puts("invalid parcel");
        return;
    }
    must(st);
    st = parcelpost_@@pp_set_route(c, «p, from, to»);
    if (st == PARCELPOST_OK) st = parcelpost_@@pp_get_quote(c, «p, carrier, service», q);
    if (st == PARCELPOST_OK) st = parcelpost_@@pp_buy_label(c, «q», label);
    if (st != PARCELPOST_OK) {
        must(parcelpost_@@pp_cancel_parcel(c, «p»));
        puts(why(st));
        return;
    }
    char tracking[PARCELPOST_TEXT_MAX];
    int64_t price = 0;
    must(parcelpost_@@pp_label_tracking(c, «label», tracking));
    must(parcelpost_@@pp_label_price(c, «label», &price));
    printf("%s %s %" PRId64 "\n", p, tracking, price);
}

int main(void) {
    static char line[4096];
    char f[9][WORD];
    char account[WORD] = "";
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "account %127s", account) != 1) return 1;
    parcelpost_client *c = parcelpost_connect();

    char status[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_account_status(c, «account», status);
    if (st == PARCELPOST_NOT_FOUND) {
        must(parcelpost_@@pp_open_account(c, «account»));
        printf("opened %s\n", account);
    } else {
        must(st);
        if (strcmp(status, "closed") == 0) {
            printf("%s closed\n", account);
            parcelpost_disconnect(c);
            return 0;
        }
    }

    int orders = 0;
    while (fgets(line, sizeof line, stdin)) {
        int n = sscanf(line, "%127s %127s %127s %127s %127s %127s %127s %127s %127s", f[0], f[1], f[2], f[3], f[4], f[5],
                       f[6], f[7], f[8]);
        if (n < 1) continue;
        if (strcmp(f[0], "deposit") == 0) {
            int64_t balance = 0;
            st = parcelpost_@@pp_deposit(c, «account, strtoll(f[1], NULL, 10)», &balance);
            if (st == PARCELPOST_INVALID) {
                puts("invalid amount");
            } else {
                must(st);
                printf("balance %" PRId64 "\n", balance);
            }
        } else if (strcmp(f[0], "address") == 0) {
            unbind(f[1]);
            char a[PARCELPOST_TEXT_MAX];
            st = parcelpost_@@pp_add_address(c, «account, f[2], f[3], f[4]», a);
            if (st == PARCELPOST_BAD_ADDRESS) {
                printf("%s bad address\n", f[1]);
            } else {
                must(st);
                if (nkeys == MAX_KEYS) return 1;
                snprintf(keys[nkeys].key, WORD, "%s", f[1]);
                snprintf(keys[nkeys].address, PARCELPOST_TEXT_MAX, "%s", a);
                nkeys++;
                printf("%s %s\n", f[1], a);
            }
        } else if (strcmp(f[0], "order") == 0) {
            printf("order %d: ", ++orders);
            order(c, account, f);
        }
    }
    int64_t balance = 0;
    must(parcelpost_@@pp_balance(c, «account», &balance));
    printf("balance %" PRId64 "\n", balance);
    parcelpost_disconnect(c);
    return 0;
}
