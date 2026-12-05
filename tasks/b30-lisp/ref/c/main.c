#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { INT, BOOL, SYM, NIL, PAIR, LAMBDA, BUILTIN };

typedef struct Env Env;
typedef struct Val {
    int kind;
    long long n;
    char *name;
    struct Val *car, *cdr;
    Env *env;
} Val;

typedef struct Binding {
    Val *sym, *val;
    struct Binding *next;
} Binding;

struct Env {
    Binding *vars;
    Env *parent;
};

static const char *builtins[] = {"+", "*", "-", "quotient", "remainder", "=", "<", ">", "cons", "car", "cdr",
                                 "list", "null?", "pair?", "not"};
static const int lo_args[] = {0, 0, 1, 2, 2, 2, 2, 2, 2, 1, 1, 0, 1, 1, 1};
static const int hi_args[] = {-1, -1, -1, 2, 2, 2, 2, 2, 2, 1, 1, -1, 1, 1, 1};
enum { B_ADD, B_MUL, B_SUB, B_QUOT, B_REM, B_EQ, B_LT, B_GT, B_CONS, B_CAR, B_CDR, B_LIST, B_NULL, B_PAIR, B_NOT,
       NBUILTINS };

static Val nil_v = {NIL, 0, NULL, NULL, NULL, NULL}, true_v = {BOOL, 1, NULL, NULL, NULL, NULL},
           false_v = {BOOL, 0, NULL, NULL, NULL, NULL};
static Val *syms[4096];
static int nsyms;
static Val *s_quote, *s_if, *s_define, *s_set, *s_lambda, *s_let, *s_begin;
static jmp_buf on_error;
static char errmsg[256];

/* Values live until exit, and closures make cycles, so memory comes from a bump arena and is never freed. */
static _Alignas(max_align_t) unsigned char arena[1 << 27];
static size_t used;

static void *alloc(size_t size) {
    size = (size + 15) & ~(size_t)15;
    if (used + size > sizeof arena) exit(1);
    used += size;
    return arena + used - size;
}

static Val *mk(int kind, long long n) {
    Val *v = alloc(sizeof *v);
    v->kind = kind;
    v->n = n;
    return v;
}

static Val *cons(Val *a, Val *b) {
    Val *v = mk(PAIR, 0);
    v->car = a;
    v->cdr = b;
    return v;
}

static Val *intern(const char *name, size_t len) {
    for (int i = 0; i < nsyms; i++) {
        if (strlen(syms[i]->name) == len && !strncmp(syms[i]->name, name, len)) return syms[i];
    }
    Val *v = mk(SYM, 0);
    v->name = alloc(len + 1);
    memcpy(v->name, name, len);
    syms[nsyms++] = v;
    return v;
}

static void fail(const char *msg, const char *arg) {
    snprintf(errmsg, sizeof errmsg, "%s%s", msg, arg);
    longjmp(on_error, 1);
}

static Binding *lookup(Env *e, Val *sym, int all) {
    for (; e; e = all ? e->parent : NULL) {
        for (Binding *b = e->vars; b; b = b->next) {
            if (b->sym == sym) return b;
        }
    }
    return NULL;
}

static void bind(Env *e, Val *sym, Val *val) {
    Binding *b = lookup(e, sym, 0);
    if (!b) {
        b = alloc(sizeof *b);
        b->sym = sym;
        b->next = e->vars;
        e->vars = b;
    }
    b->val = val;
}

static Env *new_env(Env *parent) {
    Env *e = alloc(sizeof *e);
    e->parent = parent;
    return e;
}

static const char *src;

static Val *read(void) {
    while (*src == ' ' || *src == '\n') src++;
    if (*src == '(') {
        src++;
        Val head = {PAIR, 0, NULL, NULL, &nil_v, NULL}, *tail = &head;
        for (;;) {
            while (*src == ' ' || *src == '\n') src++;
            if (*src == ')') break;
            tail = tail->cdr = cons(read(), &nil_v);
        }
        src++;
        return head.cdr;
    }
    if (*src == '\'') {
        src++;
        return cons(s_quote, cons(read(), &nil_v));
    }
    size_t len = strcspn(src, " \n()'");
    const char *tok = src;
    src += len;
    size_t digits = tok[0] == '-' ? 1 : 0;
    while (digits < len && tok[digits] >= '0' && tok[digits] <= '9') digits++;
    if (digits == len && len > (tok[0] == '-' ? 1u : 0u)) return mk(INT, strtoll(tok, NULL, 10));
    if (len == 2 && tok[0] == '#' && (tok[1] == 't' || tok[1] == 'f')) return tok[1] == 't' ? &true_v : &false_v;
    return intern(tok, len);
}

static void show(const Val *x) {
    switch (x->kind) {
    case INT: printf("%lld", x->n); return;
    case BOOL: printf(x->n ? "#t" : "#f"); return;
    case SYM: printf("%s", x->name); return;
    case NIL: printf("()"); return;
    case PAIR: break;
    default: printf("#<procedure>"); return;
    }
    putchar('(');
    for (const char *sep = ""; x->kind == PAIR; x = x->cdr, sep = " ") {
        printf("%s", sep);
        show(x->car);
    }
    if (x->kind != NIL) {
        printf(" . ");
        show(x);
    }
    putchar(')');
}

static long long num(const Val *x) {
    if (x->kind != INT) fail("type error", "");
    return x->n;
}

static Val *apply_builtin(int b, Val **xs, int n) {
    /* The arity check has passed; the defaults only spare the analyzer from guessing otherwise. */
    Val *x = n > 0 ? xs[0] : &nil_v, *y = n > 1 ? xs[1] : &nil_v;
    switch (b) {
    case B_CONS: return cons(x, y);
    case B_CAR: case B_CDR:
        if (x->kind != PAIR) fail("type error", "");
        return b == B_CAR ? x->car : x->cdr;
    case B_LIST: {
        Val *out = &nil_v;
        for (int i = n - 1; i >= 0; i--) out = cons(xs[i], out);
        return out;
    }
    case B_NULL: return x->kind == NIL ? &true_v : &false_v;
    case B_PAIR: return x->kind == PAIR ? &true_v : &false_v;
    case B_NOT: return x == &false_v ? &true_v : &false_v;
    default: break;
    }
    for (int i = 0; i < n; i++) num(xs[i]);
    if ((b == B_QUOT || b == B_REM) && y->n == 0) fail("division by zero", "");
    switch (b) {
    case B_QUOT: return mk(INT, x->n / y->n);
    case B_REM: return mk(INT, x->n % y->n);
    case B_EQ: return x->n == y->n ? &true_v : &false_v;
    case B_LT: return x->n < y->n ? &true_v : &false_v;
    case B_GT: return x->n > y->n ? &true_v : &false_v;
    case B_SUB:
        if (n == 1) return mk(INT, -x->n);
        break;
    default: break;
    }
    long long r = b == B_MUL ? 1 : b == B_SUB ? x->n : 0;
    for (int i = b == B_SUB ? 1 : 0; i < n; i++) {
        r = b == B_ADD ? r + xs[i]->n : b == B_MUL ? r * xs[i]->n : r - xs[i]->n;
    }
    return mk(INT, r);
}

static Val *eval(Val *x, Env *env);

static Val *run(Val *forms, Env *env) {
    Val *v = &nil_v;
    for (; forms->kind == PAIR; forms = forms->cdr) v = eval(forms->car, env);
    return v;
}

static Val *lambda(Val *params, Val *body, Env *env) {
    Val *f = mk(LAMBDA, 0);
    f->car = params;
    f->cdr = body;
    f->env = env;
    return f;
}

static Val *eval(Val *x, Env *env) {
    if (x->kind == SYM) {
        Binding *b = lookup(env, x, 1);
        if (!b) fail("unbound symbol: ", x->name);
        return b->val;
    }
    if (x->kind != PAIR) return x;
    Val *head = x->car, *args = x->cdr;
    if (head == s_quote) return args->car;
    if (head == s_if) return eval(eval(args->car, env) != &false_v ? args->cdr->car : args->cdr->cdr->car, env);
    if (head == s_define) {
        Val *name = args->car;
        if (name->kind == PAIR) {
            bind(env, name->car, lambda(name->cdr, args->cdr, env));
            return name->car;
        }
        bind(env, name, eval(args->cdr->car, env));
        return name;
    }
    if (head == s_set) {
        Val *v = eval(args->cdr->car, env);
        Binding *b = lookup(env, args->car, 1);
        if (!b) fail("unbound symbol: ", args->car->name);
        return b->val = v;
    }
    if (head == s_lambda) return lambda(args->car, args->cdr, env);
    if (head == s_let) {
        Env *frame = new_env(env);
        for (Val *b = args->car; b->kind == PAIR; b = b->cdr) bind(frame, b->car->car, eval(b->car->cdr->car, env));
        return run(args->cdr, frame);
    }
    if (head == s_begin) return run(args, env);
    Val *f = eval(head, env);
    int n = 0;
    for (Val *a = args; a->kind == PAIR; a = a->cdr) n++;
    Val **vals = (Val **)alloc(sizeof(Val *) * (size_t)(n + 1));
    n = 0;
    for (Val *a = args; a->kind == PAIR; a = a->cdr) vals[n++] = eval(a->car, env);
    if (f->kind == BUILTIN) {
        int b = (int)f->n;
        if (n < lo_args[b] || (hi_args[b] >= 0 && n > hi_args[b])) fail("wrong number of arguments", "");
        return apply_builtin(b, vals, n);
    }
    if (f->kind != LAMBDA) fail("not a procedure", "");
    Env *frame = new_env(f->env);
    Val *p = f->car;
    for (int i = 0; i < n && p->kind == PAIR; i++, p = p->cdr) bind(frame, p->car, vals[i]);
    int arity = 0;
    for (Val *q = f->car; q->kind == PAIR; q = q->cdr) arity++;
    if (arity != n) fail("wrong number of arguments", "");
    return run(f->cdr, frame);
}

int main(void) {
    static char buf[1 << 16];
    size_t len = fread(buf, 1, sizeof buf - 1, stdin);
    buf[len] = '\0';
    s_quote = intern("quote", 5);
    s_if = intern("if", 2);
    s_define = intern("define", 6);
    s_set = intern("set!", 4);
    s_lambda = intern("lambda", 6);
    s_let = intern("let", 3);
    s_begin = intern("begin", 5);
    Env *global = new_env(NULL);
    for (int b = 0; b < NBUILTINS; b++) {
        Val *f = mk(BUILTIN, b);
        bind(global, intern(builtins[b], strlen(builtins[b])), f);
    }
    src = buf;
    for (;;) {
        while (*src == ' ' || *src == '\n') src++;
        if (!*src) break;
        Val *form = read();
        if (setjmp(on_error)) {
            printf("error: %s\n", errmsg);
            continue;
        }
        Val *v = eval(form, global);
        if (form->kind != PAIR || form->car != s_define) {
            show(v);
            putchar('\n');
        }
    }
    return 0;
}
