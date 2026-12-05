#include <stdio.h>
#include <string.h>

typedef unsigned long long u64;

enum { PUSH, POP, DUP, OVER, SWAP, ADD, SUB, MUL, DIV, MOD, NEG, EQ, LT, GT, NOT,
       JMP, JZ, JNZ, CALL, RET, LOAD, STORE, PRINT, HALT, NOPS };
static const char *names[NOPS] = {"push", "pop", "dup", "over", "swap", "add", "sub", "mul", "div", "mod", "neg",
                                  "eq", "lt", "gt", "not", "jmp", "jz", "jnz", "call", "ret", "load", "store",
                                  "print", "halt"};
static const int pops[NOPS] = {0, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 1, 0, 1, 1, 0, 0, 0, 1, 1, 0};

static int ops[1000];
static long long args[1000], st[1000];
static struct { int ret; long long locals[8]; } frames[256];

int main(void) {
    int n, limit, sp = 0, fp = 0, pc = 0, steps = 0;
    char word[8];
    if (scanf("%d %d", &n, &limit) != 2) return 1;
    for (int i = 0; i < n; i++) {
        if (scanf("%7s", word) != 1) return 1;
        while (strcmp(names[ops[i]], word) != 0) ops[i]++;
        if ((ops[i] == PUSH || (ops[i] >= JMP && ops[i] <= CALL) || ops[i] == LOAD || ops[i] == STORE) &&
            scanf("%lld", &args[i]) != 1) return 1;
    }
    while (pc < n) {
        int op = ops[pc];
        long long arg = args[pc];
        const char *err = NULL;
        if (steps == limit) err = "step limit exceeded";
        else if (sp < pops[op]) err = "stack underflow";
        else if ((op == DIV || op == MOD) && st[sp - 1] == 0) err = "division by zero";
        else if ((op == PUSH || op == DUP || op == OVER || op == LOAD) && sp == 1000) err = "stack overflow";
        else if (op == CALL && fp == 255) err = "call stack overflow";
        else if (op == RET && fp == 0) err = "call stack underflow";
        if (err) {
            printf("error: %s at %d\n", err, pc);
            break;
        }
        steps++;
        pc++;
        long long *locals = frames[fp].locals;
        if (op >= ADD && op <= GT && op != NEG) {
            long long a = st[--sp], b = st[sp - 1], r;
            switch (op) {
            case ADD: r = (long long)((u64)b + (u64)a); break;
            case SUB: r = (long long)((u64)b - (u64)a); break;
            case MUL: r = (long long)((u64)b * (u64)a); break;
            /* -2^63 / -1 overflows in C, so dividing by -1 is negation with remainder 0. */
            case DIV: r = a == -1 ? (long long)(0 - (u64)b) : b / a; break;
            case MOD: r = a == -1 ? 0 : b % a; break;
            case EQ: r = b == a; break;
            case LT: r = b < a; break;
            default: r = b > a;
            }
            st[sp - 1] = r;
            continue;
        }
        switch (op) {
        case PUSH: st[sp++] = arg; break;
        case POP: sp--; break;
        case DUP: st[sp] = st[sp - 1]; sp++; break;
        case OVER: st[sp] = st[sp - 2]; sp++; break;
        case SWAP: { long long t = st[sp - 1]; st[sp - 1] = st[sp - 2]; st[sp - 2] = t; } break;
        case NEG: st[sp - 1] = (long long)(0 - (u64)st[sp - 1]); break;
        case NOT: st[sp - 1] = st[sp - 1] == 0; break;
        case JMP: pc = (int)arg; break;
        case JZ: if (st[--sp] == 0) pc = (int)arg; break;
        case JNZ: if (st[--sp] != 0) pc = (int)arg; break;
        case CALL:
            fp++;
            frames[fp].ret = pc;
            memset(frames[fp].locals, 0, sizeof frames[fp].locals);
            pc = (int)arg;
            break;
        case RET: pc = frames[fp--].ret; break;
        case LOAD: st[sp++] = locals[arg]; break;
        case STORE: locals[arg] = st[--sp]; break;
        case PRINT: printf("%lld\n", st[--sp]); break;
        default: pc = n;
        }
    }
    printf("stack:");
    for (int i = 0; i < sp; i++) printf(" %lld", st[i]);
    printf("\n");
    return 0;
}
