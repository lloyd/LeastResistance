import re
import sys


class LispError(Exception):
    pass


class Sym(str):
    pass


class Pair:
    def __init__(self, car, cdr):
        self.car, self.cdr = car, cdr


class Lambda:
    def __init__(self, params, body, env):
        self.params, self.body, self.env = params, body, env


class Builtin:
    def __init__(self, fn, lo, hi=None):
        self.fn, self.lo, self.hi = fn, lo, hi


class Env(dict):
    def __init__(self, parent):
        super().__init__()
        self.parent = parent

    def find(self, name):
        e = self
        while e is not None:
            if name in e:
                return e
            e = e.parent
        raise LispError(f"unbound symbol: {name}")


# Python's True and False are ints, so the Lisp booleans and nil are their own objects.
TRUE, FALSE, NIL = Sym("#t"), Sym("#f"), Sym("()")


def read(toks):
    t = next(toks)
    if t == "(":
        items = []
        while (x := read(toks)) is not None:
            items.append(x)
        return from_list(items)
    if t == ")":
        return None
    if t == "'":
        return from_list([Sym("quote"), read(toks)])
    if re.fullmatch(r"-?[0-9]+", t):
        return int(t)
    return {"#t": TRUE, "#f": FALSE}.get(t) or Sym(t)


def from_list(items):
    out = NIL
    for x in reversed(items):
        out = Pair(x, out)
    return out


def to_list(x):
    out = []
    while isinstance(x, Pair):
        out.append(x.car)
        x = x.cdr
    return out


def show(x):
    if isinstance(x, (Lambda, Builtin)):
        return "#<procedure>"
    if not isinstance(x, Pair):
        return str(x)
    parts = []
    while isinstance(x, Pair):
        parts.append(show(x.car))
        x = x.cdr
    if x is not NIL:
        parts += [".", show(x)]
    return "(" + " ".join(parts) + ")"


def ints(*xs):
    if not all(type(x) is int for x in xs):
        raise LispError("type error")
    return xs


def quotient(a, b):
    a, b = ints(a, b)
    if b == 0:
        raise LispError("division by zero")
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def car_cdr(i):
    def fn(x):
        if not isinstance(x, Pair):
            raise LispError("type error")
        return x.cdr if i else x.car
    return fn


def minus(*xs):
    ints(*xs)
    return -xs[0] if len(xs) == 1 else xs[0] - sum(xs[1:])


def product(*xs):
    p = 1
    for x in ints(*xs):
        p *= x
    return p


def boolean(b):
    return TRUE if b else FALSE


GLOBAL = Env(None)
GLOBAL.update({
    "+": Builtin(lambda *xs: sum(ints(*xs)), 0),
    "*": Builtin(product, 0),
    "-": Builtin(minus, 1),
    "quotient": Builtin(quotient, 2, 2),
    "remainder": Builtin(lambda a, b: a - b * quotient(a, b), 2, 2),
    "=": Builtin(lambda a, b: boolean(ints(a, b) and a == b), 2, 2),
    "<": Builtin(lambda a, b: boolean(ints(a, b) and a < b), 2, 2),
    ">": Builtin(lambda a, b: boolean(ints(a, b) and a > b), 2, 2),
    "cons": Builtin(Pair, 2, 2),
    "car": Builtin(car_cdr(0), 1, 1),
    "cdr": Builtin(car_cdr(1), 1, 1),
    "list": Builtin(lambda *xs: from_list(xs), 0),
    "null?": Builtin(lambda x: boolean(x is NIL), 1, 1),
    "pair?": Builtin(lambda x: boolean(isinstance(x, Pair)), 1, 1),
    "not": Builtin(lambda x: boolean(x is FALSE), 1, 1),
})


def run(forms, env):
    v = None
    for f in forms:
        v = evaluate(f, env)
    return v


def evaluate(x, env):
    if isinstance(x, Sym) and x not in (TRUE, FALSE, NIL):
        return env.find(x)[x]
    if not isinstance(x, Pair):
        return x
    head, args = x.car, to_list(x.cdr)
    if head == "quote":
        return args[0]
    if head == "if":
        return evaluate(args[1] if evaluate(args[0], env) is not FALSE else args[2], env)
    if head == "define":
        if isinstance(args[0], Pair):
            env[args[0].car] = Lambda(to_list(args[0].cdr), args[1:], env)
            return args[0].car
        env[args[0]] = evaluate(args[1], env)
        return args[0]
    if head == "set!":
        v = evaluate(args[1], env)
        env.find(args[0])[args[0]] = v
        return v
    if head == "lambda":
        return Lambda(to_list(args[0]), args[1:], env)
    if head == "let":
        frame = Env(env)
        frame.update({b.car: evaluate(b.cdr.car, env) for b in to_list(args[0])})
        return run(args[1:], frame)
    if head == "begin":
        return run(args, env)
    f = evaluate(head, env)
    vals = [evaluate(a, env) for a in args]
    if isinstance(f, Builtin):
        if len(vals) < f.lo or (f.hi is not None and len(vals) > f.hi):
            raise LispError("wrong number of arguments")
        return f.fn(*vals)
    if not isinstance(f, Lambda):
        raise LispError("not a procedure")
    if len(vals) != len(f.params):
        raise LispError("wrong number of arguments")
    frame = Env(f.env)
    frame.update(zip(f.params, vals, strict=True))
    return run(f.body, frame)


sys.setrecursionlimit(10000)
toks = re.findall(r"[()']|[^\s()']+", sys.stdin.read())
out = []
for form in to_list(read(iter(["(", *toks, ")"]))):
    try:
        v = evaluate(form, GLOBAL)
        if not (isinstance(form, Pair) and form.car == "define"):
            out.append(show(v))
    except LispError as e:
        out.append(f"error: {e}")
print("\n".join(out))
