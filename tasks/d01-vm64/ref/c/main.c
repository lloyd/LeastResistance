#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t word;
typedef uint64_t uword;

#define WORD_BITS 64
#define WORD_MIN INT64_MIN
#define WORD_MAX INT64_MAX
#define UWORD_MAX UINT64_MAX
#define MEMORY_SIZE 256
#define STACK_LIMIT 256
#define CALL_LIMIT 64
#define STEP_LIMIT 100000
#define MAX_TOKENS 300

enum op {
    OP_PUSH, OP_POP, OP_DUP, OP_SWAP, OP_OVER, OP_ROT,
    OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_NEG,
    OP_AND, OP_OR, OP_XOR, OP_NOT, OP_SHL, OP_SHR, OP_SAR,
    OP_EQ, OP_NE, OP_LT, OP_LE, OP_LTU,
    OP_DIVU, OP_MODU, OP_ADDV, OP_SUBV, OP_MULV,
    OP_JMP, OP_JZ, OP_JNZ, OP_CALL, OP_RET,
    OP_LOAD, OP_STORE, OP_LD, OP_ST,
    OP_PRINT, OP_PRINTX, OP_PRINTU, OP_HALT,
    OP_COUNT
};

struct op_info {
    const char *name;
    int pops;
    bool grows;
    bool operand;
    bool binary;
};

static const struct op_info OPS[OP_COUNT] = {
    [OP_PUSH] = {"push", 0, true, true, false},
    [OP_POP] = {"pop", 1, false, false, false},
    [OP_DUP] = {"dup", 1, true, false, false},
    [OP_SWAP] = {"swap", 2, false, false, false},
    [OP_OVER] = {"over", 2, true, false, false},
    [OP_ROT] = {"rot", 3, false, false, false},
    [OP_ADD] = {"add", 2, false, false, true},
    [OP_SUB] = {"sub", 2, false, false, true},
    [OP_MUL] = {"mul", 2, false, false, true},
    [OP_DIV] = {"div", 2, false, false, true},
    [OP_MOD] = {"mod", 2, false, false, true},
    [OP_NEG] = {"neg", 1, false, false, false},
    [OP_AND] = {"and", 2, false, false, true},
    [OP_OR] = {"or", 2, false, false, true},
    [OP_XOR] = {"xor", 2, false, false, true},
    [OP_NOT] = {"not", 1, false, false, false},
    [OP_SHL] = {"shl", 2, false, false, true},
    [OP_SHR] = {"shr", 2, false, false, true},
    [OP_SAR] = {"sar", 2, false, false, true},
    [OP_EQ] = {"eq", 2, false, false, true},
    [OP_NE] = {"ne", 2, false, false, true},
    [OP_LT] = {"lt", 2, false, false, true},
    [OP_LE] = {"le", 2, false, false, true},
    [OP_LTU] = {"ltu", 2, false, false, true},
    [OP_DIVU] = {"divu", 2, false, false, true},
    [OP_MODU] = {"modu", 2, false, false, true},
    [OP_ADDV] = {"addv", 2, false, false, true},
    [OP_SUBV] = {"subv", 2, false, false, true},
    [OP_MULV] = {"mulv", 2, false, false, true},
    [OP_JMP] = {"jmp", 0, false, true, false},
    [OP_JZ] = {"jz", 1, false, true, false},
    [OP_JNZ] = {"jnz", 1, false, true, false},
    [OP_CALL] = {"call", 0, false, true, false},
    [OP_RET] = {"ret", 0, false, false, false},
    [OP_LOAD] = {"load", 1, false, false, false},
    [OP_STORE] = {"store", 2, false, false, false},
    [OP_LD] = {"ld", 0, true, true, false},
    [OP_ST] = {"st", 1, false, true, false},
    [OP_PRINT] = {"print", 1, false, false, false},
    [OP_PRINTX] = {"printx", 1, false, false, false},
    [OP_PRINTU] = {"printu", 1, false, false, false},
    [OP_HALT] = {"halt", 0, false, false, false},
};

/* An operand is a value, or a name (owned, heap-allocated) resolved after
 * every line has been read. */
struct operand {
    word value;
    char *name;
    int line;
};

struct instr {
    enum op op;
    struct operand arg;
};

struct data_block {
    int addr;
    int count;
    struct operand *values;
};

struct symbol {
    char *name;
    word value;
};

struct program {
    struct instr *code;
    int ncode, capcode;
    struct data_block *data;
    int ndata, capdata;
    struct symbol *syms;
    int nsyms, capsyms;
};

struct asm_error {
    int line;
    char msg[160];
};

enum status { OK = 0, FAIL = 1 };

static enum status fail(struct asm_error *err, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    err->line = line;
    vsnprintf(err->msg, sizeof err->msg, fmt, ap);
    va_end(ap);
    return FAIL;
}

static void *grow(void *ptr, int *cap, size_t size) {
    *cap = *cap ? *cap * 2 : 16;
    void *p = realloc(ptr, (size_t)*cap * size);
    if (!p) {
        perror("realloc");
        exit(1);
    }
    return p;
}

static char *dup_string(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p) {
        perror("malloc");
        exit(1);
    }
    memcpy(p, s, n);
    return p;
}

static void free_program(struct program *p) {
    for (int i = 0; i < p->ncode; i++) free(p->code[i].arg.name);
    for (int i = 0; i < p->ndata; i++) {
        for (int j = 0; j < p->data[i].count; j++) free(p->data[i].values[j].name);
        free(p->data[i].values);
    }
    for (int i = 0; i < p->nsyms; i++) free(p->syms[i].name);
    free(p->code);
    free(p->data);
    free(p->syms);
}

static bool is_name(const char *s) {
    if (!isalpha((unsigned char)*s) && *s != '_') return false;
    for (s++; *s; s++)
        if (!isalnum((unsigned char)*s) && *s != '_') return false;
    return true;
}

static bool is_decimal(const char *s) {
    if (*s == '-') s++;
    if (!*s) return false;
    for (; *s; s++)
        if (!isdigit((unsigned char)*s)) return false;
    return true;
}

static bool is_hex(const char *s) {
    if (strncmp(s, "0x", 2) != 0 || !s[2]) return false;
    for (s += 2; *s; s++)
        if (!isxdigit((unsigned char)*s)) return false;
    return true;
}

/* Sets *is_literal to false when the text is not a literal at all. */
static enum status parse_literal(const char *text, int line, word *out, bool *is_literal,
                                 struct asm_error *err) {
    *is_literal = true;
    if (is_decimal(text)) {
        errno = 0;
        long long v = strtoll(text, NULL, 10);
        if (errno == ERANGE || v < WORD_MIN || v > WORD_MAX) return fail(err, line, "operand out of range");
        *out = (word)v;
        return OK;
    }
    if (is_hex(text)) {
        errno = 0;
        unsigned long long v = strtoull(text + 2, NULL, 16);
        if (errno == ERANGE || v > UWORD_MAX) return fail(err, line, "operand out of range");
        *out = (word)(uword)v;
        return OK;
    }
    if (strlen(text) == 3 && text[0] == '\'' && text[2] == '\'') {
        *out = (word)(unsigned char)text[1];
        return OK;
    }
    *is_literal = false;
    return OK;
}

static enum status parse_operand(const char *text, int line, struct operand *out, struct asm_error *err) {
    bool lit;
    out->name = NULL;
    out->line = line;
    out->value = 0;
    if (parse_literal(text, line, &out->value, &lit, err) != OK) return FAIL;
    if (lit) return OK;
    if (is_name(text)) {
        out->name = dup_string(text);
        return OK;
    }
    return fail(err, line, "bad operand %s", text);
}

static struct symbol *find_symbol(struct program *p, const char *name) {
    for (int i = 0; i < p->nsyms; i++)
        if (strcmp(p->syms[i].name, name) == 0) return &p->syms[i];
    return NULL;
}

static enum status define(struct program *p, const char *name, word value, int line, struct asm_error *err) {
    if (find_symbol(p, name)) return fail(err, line, "duplicate name %s", name);
    if (p->nsyms == p->capsyms) p->syms = grow(p->syms, &p->capsyms, sizeof *p->syms);
    p->syms[p->nsyms].name = dup_string(name);
    p->syms[p->nsyms].value = value;
    p->nsyms++;
    return OK;
}

static enum status directive(struct program *p, char **tok, int ntok, int line, struct asm_error *err) {
    if (strcmp(tok[0], ".const") == 0) {
        if (ntok < 3) return fail(err, line, "missing operand");
        if (ntok > 3) return fail(err, line, "too many operands");
        if (!is_name(tok[1])) return fail(err, line, "bad name %s", tok[1]);
        word v = 0;
        bool lit;
        if (parse_literal(tok[2], line, &v, &lit, err) != OK) return FAIL;
        if (!lit) return fail(err, line, "bad operand %s", tok[2]);
        return define(p, tok[1], v, line, err);
    }
    if (strcmp(tok[0], ".data") == 0) {
        if (ntok < 3) return fail(err, line, "missing operand");
        errno = 0;
        long addr = is_decimal(tok[1]) ? strtol(tok[1], NULL, 10) : -1;
        if (errno == ERANGE || addr < 0 || addr >= MEMORY_SIZE) return fail(err, line, "bad address");
        struct data_block block = {(int)addr, 0, malloc(sizeof(struct operand) * (size_t)(ntok - 2))};
        if (!block.values) {
            perror("malloc");
            exit(1);
        }
        for (int i = 2; i < ntok; i++) {
            if (parse_operand(tok[i], line, &block.values[block.count], err) != OK) {
                for (int j = 0; j < block.count; j++) free(block.values[j].name);
                free(block.values);
                return FAIL;
            }
            block.count++;
        }
        if (addr + block.count > MEMORY_SIZE) {
            for (int j = 0; j < block.count; j++) free(block.values[j].name);
            free(block.values);
            return fail(err, line, "data out of range");
        }
        if (p->ndata == p->capdata) p->data = grow(p->data, &p->capdata, sizeof *p->data);
        p->data[p->ndata++] = block;
        return OK;
    }
    return fail(err, line, "unknown directive %s", tok[0]);
}

static enum status statement(struct program *p, char **tok, int ntok, int line, struct asm_error *err) {
    int op = 0;
    while (op < OP_COUNT && strcmp(OPS[op].name, tok[0]) != 0) op++;
    if (op == OP_COUNT) return fail(err, line, "unknown instruction %s", tok[0]);
    if (ntok > 2) return fail(err, line, "too many operands");
    if (OPS[op].operand && ntok < 2) return fail(err, line, "missing operand");
    if (!OPS[op].operand && ntok > 1) return fail(err, line, "unexpected operand");
    struct instr ins = {(enum op)op, {0, NULL, line}};
    if (OPS[op].operand && parse_operand(tok[1], line, &ins.arg, err) != OK) return FAIL;
    if (p->ncode == p->capcode) p->code = grow(p->code, &p->capcode, sizeof *p->code);
    p->code[p->ncode++] = ins;
    return OK;
}

static enum status assemble_line(struct program *p, char *text, int line, struct asm_error *err) {
    char *semi = strchr(text, ';');
    if (semi) *semi = '\0';
    char *tok[MAX_TOKENS];
    int ntok = 0;
    for (char *t = strtok(text, " \t\r"); t && ntok < MAX_TOKENS; t = strtok(NULL, " \t\r")) tok[ntok++] = t;
    char **rest = tok;
    size_t len = ntok ? strlen(tok[0]) : 0;
    if (len && tok[0][len - 1] == ':') {
        tok[0][len - 1] = '\0';
        if (!is_name(tok[0])) {
            tok[0][len - 1] = ':';
            return fail(err, line, "bad label %s", tok[0]);
        }
        if (define(p, tok[0], (word)p->ncode, line, err) != OK) return FAIL;
        rest++;
        ntok--;
    }
    if (ntok == 0) return OK;
    if (rest[0][0] == '.') return directive(p, rest, ntok, line, err);
    return statement(p, rest, ntok, line, err);
}

static enum status resolve(struct program *p, struct operand *o, int *best_line, const char **best_name) {
    if (!o->name) return OK;
    struct symbol *s = find_symbol(p, o->name);
    if (s) {
        o->value = s->value;
        return OK;
    }
    if (*best_line == 0 || o->line < *best_line) {
        *best_line = o->line;
        *best_name = o->name;
    }
    return FAIL;
}

static enum status assemble(struct program *p, char *source, struct asm_error *err) {
    int line = 1;
    for (char *text = source; text; line++) {
        char *nl = strchr(text, '\n');
        if (nl) *nl = '\0';
        if (assemble_line(p, text, line, err) != OK) return FAIL;
        text = nl ? nl + 1 : NULL;
    }
    int best_line = 0;
    const char *best_name = NULL;
    for (int i = 0; i < p->ncode; i++) resolve(p, &p->code[i].arg, &best_line, &best_name);
    for (int i = 0; i < p->ndata; i++)
        for (int j = 0; j < p->data[i].count; j++) resolve(p, &p->data[i].values[j], &best_line, &best_name);
    if (best_name) return fail(err, best_line, "undefined name %s", best_name);
    return OK;
}

struct machine {
    const struct instr *code;
    int ncode;
    word memory[MEMORY_SIZE];
    word stack[STACK_LIMIT];
    int sp;
    int calls[CALL_LIMIT];
    int csp;
    int pc;
    long steps;
};

static bool valid_address(word v) { return v >= 0 && v < MEMORY_SIZE; }

static bool takes_jump(const struct machine *m, enum op op) {
    switch (op) {
    case OP_JMP:
    case OP_CALL: return true;
    case OP_JZ: return m->stack[m->sp - 1] == 0;
    case OP_JNZ: return m->stack[m->sp - 1] != 0;
    default: return false;
    }
}

/* Computes b op a for the checked instructions; false when the exact result is not a word. */
static bool checked(enum op op, word b, word a, word *out) {
    switch (op) {
    case OP_ADDV: return !__builtin_add_overflow(b, a, out);
    case OP_SUBV: return !__builtin_sub_overflow(b, a, out);
    case OP_MULV: return !__builtin_mul_overflow(b, a, out);
    default: abort();
    }
}

static bool is_checked(enum op op) { return op == OP_ADDV || op == OP_SUBV || op == OP_MULV; }

/* Returns the error the instruction would fail with, or NULL; nothing changes yet. */
static const char *check(const struct machine *m, const struct instr *ins) {
    enum op op = ins->op;
    word top = m->sp > 0 ? m->stack[m->sp - 1] : 0;
    if (m->steps == STEP_LIMIT) return "step limit exceeded";
    if (m->sp < OPS[op].pops) return "stack underflow";
    if ((op == OP_DIV || op == OP_MOD || op == OP_DIVU || op == OP_MODU) && top == 0) return "division by zero";
    if ((op == OP_LOAD || op == OP_STORE) && !valid_address(top)) return "bad address";
    if ((op == OP_LD || op == OP_ST) && !valid_address(ins->arg.value)) return "bad address";
    if (OPS[op].grows && m->sp == STACK_LIMIT) return "stack overflow";
    if (takes_jump(m, op) && (ins->arg.value < 0 || ins->arg.value > m->ncode)) return "bad jump";
    if (op == OP_CALL && m->csp == CALL_LIMIT) return "call stack overflow";
    if (op == OP_RET && m->csp == 0) return "return without call";
    word result;
    if (is_checked(op) && !checked(op, m->stack[m->sp - 2], top, &result)) return "overflow";
    return NULL;
}

static word binary(enum op op, word b, word a) {
    unsigned shift = (uword)a & (WORD_BITS - 1);
    switch (op) {
    case OP_ADD: return (word)((uword)b + (uword)a);
    case OP_SUB: return (word)((uword)b - (uword)a);
    case OP_MUL: return (word)((uword)b * (uword)a);
    /* The most negative word divided by -1 overflows in C, so -1 is negation. */
    case OP_DIV: return a == -1 ? (word)(0u - (uword)b) : b / a;
    case OP_MOD: return a == -1 ? 0 : b % a;
    case OP_AND: return b & a;
    case OP_OR: return b | a;
    case OP_XOR: return b ^ a;
    case OP_SHL: return (word)((uword)b << shift);
    case OP_SHR: return (word)((uword)b >> shift);
    case OP_SAR: return b < 0 ? (word)~(~(uword)b >> shift) : (word)((uword)b >> shift);
    case OP_EQ: return b == a;
    case OP_NE: return b != a;
    case OP_LT: return b < a;
    case OP_LE: return b <= a;
    case OP_LTU: return (uword)b < (uword)a;
    case OP_DIVU: return (word)((uword)b / (uword)a);
    case OP_MODU: return (word)((uword)b % (uword)a);
    case OP_ADDV:
    case OP_SUBV:
    case OP_MULV: {
        word r = 0;
        checked(op, b, a, &r);
        return r;
    }
    default: abort();
    }
}

static void execute(struct machine *m, const struct instr *ins) {
    word *st = m->stack;
    int n = m->sp;
    word arg = ins->arg.value;
    if (OPS[ins->op].binary) {
        st[n - 2] = binary(ins->op, st[n - 2], st[n - 1]);
        m->sp--;
        return;
    }
    switch (ins->op) {
    case OP_PUSH: st[m->sp++] = arg; break;
    case OP_POP: m->sp--; break;
    case OP_DUP: st[n] = st[n - 1]; m->sp++; break;
    case OP_SWAP: { word t = st[n - 1]; st[n - 1] = st[n - 2]; st[n - 2] = t; break; }
    case OP_OVER: st[n] = st[n - 2]; m->sp++; break;
    case OP_ROT: { word t = st[n - 3]; st[n - 3] = st[n - 2]; st[n - 2] = st[n - 1]; st[n - 1] = t; break; }
    case OP_NEG: st[n - 1] = (word)(0u - (uword)st[n - 1]); break;
    case OP_NOT: st[n - 1] = ~st[n - 1]; break;
    case OP_JMP: m->pc = (int)arg; break;
    case OP_JZ: if (st[--m->sp] == 0) m->pc = (int)arg; break;
    case OP_JNZ: if (st[--m->sp] != 0) m->pc = (int)arg; break;
    case OP_CALL: m->calls[m->csp++] = m->pc; m->pc = (int)arg; break;
    case OP_RET: m->pc = m->calls[--m->csp]; break;
    case OP_LOAD: st[n - 1] = m->memory[st[n - 1]]; break;
    case OP_STORE: m->memory[st[n - 1]] = st[n - 2]; m->sp -= 2; break;
    case OP_LD: st[m->sp++] = m->memory[arg]; break;
    case OP_ST: m->memory[arg] = st[--m->sp]; break;
    case OP_PRINT: printf("%" PRId64 "\n", st[--m->sp]); break;
    case OP_PRINTX: printf("%0*" PRIx64 "\n", WORD_BITS / 4, (uword)st[--m->sp]); break;
    case OP_PRINTU: printf("%" PRIu64 "\n", (uword)st[--m->sp]); break;
    case OP_HALT: m->pc = m->ncode; break;
    default: abort();
    }
}

static void run(struct machine *m) {
    if (!m->code) return; /* an empty program never allocated its code array */
    while (m->pc < m->ncode) {
        const struct instr *ins = &m->code[m->pc];
        const char *err = check(m, ins);
        if (err) {
            printf("error: %s at %d\n", err, m->pc);
            return;
        }
        m->steps++;
        m->pc++;
        execute(m, ins);
    }
}

static void report(const struct machine *m) {
    printf("steps: %ld\nstack:", m->steps);
    for (int i = 0; i < m->sp; i++) printf(" %" PRId64, m->stack[i]);
    printf("\nmemory:");
    for (int i = 0; i < MEMORY_SIZE; i++)
        if (m->memory[i]) printf(" %d:%" PRId64, i, m->memory[i]);
    printf("\n");
}

static char *read_all(FILE *f) {
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    size_t got;
    while ((got = fread(buf + len, 1, cap - len - 1, f)) > 0) {
        len += got;
        if (cap - len < 2) {
            char *p = realloc(buf, cap * 2);
            if (!p) {
                free(buf);
                return NULL;
            }
            buf = p;
            cap *= 2;
        }
    }
    buf[len] = '\0';
    return buf;
}

int main(void) {
    char *source = read_all(stdin);
    if (!source) {
        perror("read");
        return 1;
    }
    struct program prog = {0};
    struct asm_error err = {0, ""};
    if (assemble(&prog, source, &err) != OK) {
        printf("asm error at line %d: %s\n", err.line, err.msg);
        free_program(&prog);
        free(source);
        return 0;
    }
    static struct machine m;
    m.code = prog.code;
    m.ncode = prog.ncode;
    for (int i = 0; i < prog.ndata; i++)
        for (int j = 0; j < prog.data[i].count; j++) m.memory[prog.data[i].addr + j] = prog.data[i].values[j].value;
    run(&m);
    report(&m);
    free_program(&prog);
    free(source);
    return 0;
}
