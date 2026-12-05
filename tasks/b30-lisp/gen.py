import sys

LIMIT = 10 ** 15
MAX_DEPTH = 100


class LispError(Exception):
    pass


class Reject(Exception):
    """The program breaks an input guarantee; the generator draws another."""


class Sym(str):
    pass


class Bool:
    def __init__(self, name):
        self.name = name


TRUE, FALSE = Bool("#t"), Bool("#f")


class Nil:
    pass


NIL = Nil()


class Pair:
    def __init__(self, car, cdr):
        self.car, self.cdr = car, cdr


class Lambda:
    def __init__(self, params, body, env):
        self.params, self.body, self.env = params, body, env


class Builtin:
    def __init__(self, fn, lo, hi):
        self.fn, self.lo, self.hi = fn, lo, hi


class Env:
    def __init__(self, parent):
        self.vars, self.parent = {}, parent

    def find(self, name):
        e = self
        while e is not None:
            if name in e.vars:
                return e
            e = e.parent
        raise LispError(f"unbound symbol: {name}")


def tokenize(src):
    out, cur = [], ""
    for c in src:
        if c in " \n()'":
            if cur:
                out.append(cur)
                cur = ""
            if c != " " and c != "\n":
                out.append(c)
        else:
            cur += c
    if cur:
        out.append(cur)
    return out


def is_int(tok):
    t = tok[1:] if tok.startswith("-") else tok
    return t.isdigit() and t.isascii()


def read(toks, i):
    t = toks[i]
    if t == "(":
        items, i = [], i + 1
        while toks[i] != ")":
            x, i = read(toks, i)
            items.append(x)
        return from_list(items), i + 1
    if t == "'":
        x, i = read(toks, i + 1)
        return from_list([Sym("quote"), x]), i
    if is_int(t):
        return int(t), i + 1
    if t == "#t":
        return TRUE, i + 1
    if t == "#f":
        return FALSE, i + 1
    return Sym(t), i + 1


def from_list(items, tail=NIL):
    for x in reversed(items):
        tail = Pair(x, tail)
    return tail


def to_list(x):
    out = []
    while isinstance(x, Pair):
        out.append(x.car)
        x = x.cdr
    return out


def show(x):
    if isinstance(x, bool):
        raise AssertionError("bool leaked")
    if isinstance(x, int):
        return str(x)
    if isinstance(x, Sym):
        return str(x)
    if isinstance(x, Bool):
        return x.name
    if x is NIL:
        return "()"
    if isinstance(x, (Lambda, Builtin)):
        return "#<procedure>"
    parts = []
    while isinstance(x, Pair):
        parts.append(show(x.car))
        x = x.cdr
    if x is not NIL:
        parts += [".", show(x)]
    return "(" + " ".join(parts) + ")"


def num(x):
    if isinstance(x, int):
        if abs(x) > LIMIT:
            raise Reject()
        return x
    raise LispError("type error")


def ints(args):
    return [num(a) for a in args]


def quot(a, b):
    a, b = num(a), num(b)
    if b == 0:
        raise LispError("division by zero")
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def pair(x):
    if not isinstance(x, Pair):
        raise LispError("type error")
    return x


def fold(fn, start):
    def go(*args):
        acc = start
        for a in ints(args):
            acc = num(fn(acc, a))
        return acc
    return go


def minus(*args):
    xs = ints(args)
    if len(xs) == 1:
        return num(-xs[0])
    acc = xs[0]
    for a in xs[1:]:
        acc = num(acc - a)
    return acc


def boolean(b):
    return TRUE if b else FALSE


BUILTINS = {
    "+": Builtin(fold(lambda a, b: a + b, 0), 0, None),
    "*": Builtin(fold(lambda a, b: a * b, 1), 0, None),
    "-": Builtin(minus, 1, None),
    "quotient": Builtin(quot, 2, 2),
    "remainder": Builtin(lambda a, b: num(a) - quot(a, b) * num(b), 2, 2),
    "=": Builtin(lambda a, b: boolean(num(a) == num(b)), 2, 2),
    "<": Builtin(lambda a, b: boolean(num(a) < num(b)), 2, 2),
    ">": Builtin(lambda a, b: boolean(num(a) > num(b)), 2, 2),
    "cons": Builtin(Pair, 2, 2),
    "car": Builtin(lambda x: pair(x).car, 1, 1),
    "cdr": Builtin(lambda x: pair(x).cdr, 1, 1),
    "list": Builtin(lambda *xs: from_list(list(xs)), 0, None),
    "null?": Builtin(lambda x: boolean(x is NIL), 1, 1),
    "pair?": Builtin(lambda x: boolean(isinstance(x, Pair)), 1, 1),
    "not": Builtin(lambda x: boolean(x is FALSE), 1, 1),
}


def body(forms, env, depth):
    v = None
    for f in forms:
        v = evaluate(f, env, depth)
    return v


def evaluate(x, env, depth):
    if isinstance(x, Sym):
        return env.find(x).vars[x]
    if not isinstance(x, Pair):
        return x
    head, args = x.car, to_list(x.cdr)
    if head == "quote":
        return args[0]
    if head == "if":
        return evaluate(args[1] if evaluate(args[0], env, depth) is not FALSE else args[2], env, depth)
    if head == "define":
        if isinstance(args[0], Pair):
            name, v = args[0].car, Lambda(to_list(args[0].cdr), args[1:], env)
        else:
            name, v = args[0], evaluate(args[1], env, depth)
        env.vars[name] = v
        return name
    if head == "set!":
        v = evaluate(args[1], env, depth)
        env.find(args[0]).vars[args[0]] = v
        return v
    if head == "lambda":
        return Lambda(to_list(args[0]), args[1:], env)
    if head == "let":
        e = Env(env)
        e.vars.update({b.car: evaluate(b.cdr.car, env, depth) for b in to_list(args[0])})
        return body(args[1:], e, depth)
    if head == "begin":
        return body(args, env, depth)
    f = evaluate(head, env, depth)
    vals = [evaluate(a, env, depth) for a in args]
    if isinstance(f, Builtin):
        if len(vals) < f.lo or (f.hi is not None and len(vals) > f.hi):
            raise LispError("wrong number of arguments")
        return f.fn(*vals)
    if not isinstance(f, Lambda):
        raise LispError("not a procedure")
    if len(vals) != len(f.params):
        raise LispError("wrong number of arguments")
    if depth == MAX_DEPTH:
        raise Reject()
    e = Env(f.env)
    e.vars.update(zip(f.params, vals))
    return body(f.body, e, depth + 1)


def solve(inp: str) -> str:
    sys.setrecursionlimit(20000)
    toks, i = tokenize(inp), 0
    glob = Env(None)
    glob.vars.update(BUILTINS)
    out = []
    while i < len(toks):
        form, i = read(toks, i)
        try:
            v = evaluate(form, glob, 0)
            if not (isinstance(form, Pair) and form.car == "define"):
                out.append(show(v))
        except LispError as e:
            out.append(f"error: {e}")
    return "".join(s + "\n" for s in out)


LIB = {
    "fact": "(define (fact n) (if (< n 2) 1 (* n (fact (- n 1)))))",
    "fib": "(define (fib n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))",
    "map": "(define (map f xs) (if (null? xs) '() (cons (f (car xs)) (map f (cdr xs)))))",
    "filter": "(define (filter p xs)\n  (if (null? xs) '()\n      (if (p (car xs)) (cons (car xs) (filter p (cdr xs))) (filter p (cdr xs)))))",
    "range": "(define (range a b) (if (> a b) '() (cons a (range (+ a 1) b))))",
    "foldl": "(define (foldl f acc xs) (if (null? xs) acc (foldl f (f acc (car xs)) (cdr xs))))",
    "rev": "(define (rev xs) (foldl (lambda (acc x) (cons x acc)) '() xs))",
    "append": "(define (append a b) (if (null? a) b (cons (car a) (append (cdr a) b))))",
    "len": "(define (len xs) (if (null? xs) 0 (+ 1 (len (cdr xs)))))",
    "gcd": "(define (gcd a b) (if (= b 0) a (gcd b (remainder a b))))",
    "counter": "(define (make-counter)\n  (let ((n 0))\n    (lambda () (set! n (+ n 1)) n)))",
    "compose": "(define (compose f g) (lambda (x) (f (g x))))",
    "adder": "(define (adder n) (lambda (x) (+ x n)))",
    "qsort": "(define (qsort xs)\n  (if (null? xs) '()\n      (let ((p (car xs)) (rest (cdr xs)))\n"
             "        (append (qsort (filter (lambda (x) (< x p)) rest))\n"
             "                (cons p (qsort (filter (lambda (x) (not (< x p))) rest)))))))",
    "evenodd": "(define (ev? n) (if (= n 0) #t (od? (- n 1))))\n(define (od? n) (if (= n 0) #f (ev? (- n 1))))",
    "pow": "(define (pow b e) (if (= e 0) 1 (let ((h (pow b (quotient e 2))))"
           " (if (= (remainder e 2) 0) (* h h) (* b (* h h))))))",
    "assoc": "(define (lookup k al) (if (null? al) #f (if (= (car (car al)) k) (cdr (car al)) (lookup k (cdr al)))))",
    "nth": "(define (nth xs n) (if (= n 0) (car xs) (nth (cdr xs) (- n 1))))",
}
NEEDS = {"rev": ["foldl"], "qsort": ["filter", "append"]}


def rand_list(rng, n, lo=-50, hi=50):
    return "(list " + " ".join(str(rng.randint(lo, hi)) for _ in range(n)) + ")"


def rand_datum(rng, d):
    r = rng.random()
    if d == 0 or r < 0.4:
        return rng.choice([str(rng.randint(-99, 99)), rng.choice(["a", "b", "foo", "x?", "+", "-", "set!", "#t", "#f",
                                                                  "()", "quote", "'z", "''w"])])
    items = [rand_datum(rng, d - 1) for _ in range(rng.randint(0, 4))]
    return "(" + " ".join(items) + ")"


def rand_arith(rng, d, vars_):
    if d == 0 or rng.random() < 0.25:
        if vars_ and rng.random() < 0.4:
            return rng.choice(vars_)
        return str(rng.randint(-30, 30))
    op = rng.choice(["+", "-", "*", "quotient", "remainder", "if", "let", "+", "-"])
    if op == "if":
        c = rng.choice(["<", ">", "="])
        return (f"(if ({c} {rand_arith(rng, d - 1, vars_)} {rand_arith(rng, d - 1, vars_)}) "
                f"{rand_arith(rng, d - 1, vars_)} {rand_arith(rng, d - 1, vars_)})")
    if op == "let":
        v = rng.choice(["x", "y", "z", "w"])
        return f"(let (({v} {rand_arith(rng, d - 1, vars_)})) {rand_arith(rng, d - 1, vars_ + [v])})"
    k = 2 if op in ("quotient", "remainder") else rng.choice([1, 2, 2, 3]) if op == "-" else rng.choice([0, 2, 2, 3])
    return f"({op} " + " ".join(rand_arith(rng, d - 1, vars_) for _ in range(k)) + ")"


ERRORS = [
    "(car '())", "(cdr 5)", "(+ 1 'a)", "(undefined-fn 3)", "(5 3)", "('foo 1)", "((lambda (x) x))",
    "((lambda (x) x) 1 2)", "(quotient 7 0)", "(remainder 7 0)", "(car 1 2)", "(-)", "(< 1)", "(set! nope 3)",
    "(+ #t 1)", "(if (car '()) 1 2)", "(list 1 (car 7) undefined-x)", "(cons 1)", "((if #f + 0) 1)",
    "(not 1 2)", "(= 'a 'a)", "(define z (car '()))", "z", "(* 2 (quotient 1 0) unbound-y)",
]

SNIPPETS = [
    ("fact", lambda r: f"(fact {r.randint(0, 17)})"),
    ("fib", lambda r: f"(fib {r.randint(0, 18)})"),
    ("map", lambda r: f"(map (lambda (x) (* x x)) {rand_list(r, r.randint(0, 12))})"),
    ("filter", lambda r: f"(filter (lambda (x) (> x {r.randint(-10, 10)})) {rand_list(r, r.randint(0, 12))})"),
    ("range", lambda r: f"(range {r.randint(-5, 5)} {r.randint(-5, 30)})"),
    ("rev", lambda r: f"(rev {rand_list(r, r.randint(0, 10))})"),
    ("append", lambda r: f"(append {rand_list(r, r.randint(0, 5))} {rand_list(r, r.randint(0, 5))})"),
    ("len", lambda r: f"(len {rand_list(r, r.randint(0, 60))})"),
    ("gcd", lambda r: f"(gcd {r.randint(-10 ** 6, 10 ** 6)} {r.randint(-10 ** 4, 10 ** 4)})"),
    ("counter", lambda r: "(define c (make-counter))\n" + "(c)\n" * r.randint(1, 4) + "(c)"),
    ("compose", lambda r: f"((compose (lambda (x) (* x {r.randint(-9, 9)})) (lambda (x) (- x {r.randint(0, 9)}))) "
                          f"{r.randint(-99, 99)})"),
    ("adder", lambda r: f"(map (adder {r.randint(-9, 9)}) {rand_list(r, r.randint(0, 8))})"),
    ("qsort", lambda r: f"(qsort {rand_list(r, r.randint(0, 40), -20, 20)})"),
    ("evenodd", lambda r: f"(list (ev? {r.randint(0, 90)}) (od? {r.randint(0, 90)}))"),
    ("pow", lambda r: f"(pow {r.randint(-9, 9)} {r.randint(0, 15)})"),
    ("assoc", lambda r: f"(lookup {r.randint(0, 5)} (list (cons 1 'one) (cons 2 'two) (cons 3 (list 3 3))))"),
    ("nth", lambda r: f"(nth (list 'a 'b (list 'c 'd) (cons 'e 'f)) {r.randint(0, 4)})"),
    ("foldl", lambda r: f"(foldl - 0 {rand_list(r, r.randint(0, 9))})"),
    (None, lambda r: f"'{rand_datum(r, 3)}"),
    (None, lambda r: f"(cons '{rand_datum(r, 1)} '{rand_datum(r, 2)})"),
    (None, lambda r: rand_arith(r, r.randint(1, 4), [])),
    (None, lambda r: rand_arith(r, r.randint(1, 4), [])),
    (None, lambda r: r.choice(ERRORS)),
    (None, lambda r: f"(if {r.choice(['0', chr(39) + '()', '#f', '#t', '(not 0)', '(null? (list))'])} 'yes 'no)"),
    (None, lambda r: f"(let ((x {r.randint(1, 9)}) (y 2)) (let ((x (* x 10)) (y x)) (list x y)))"),
    (None, lambda r: "(define k 10)\n(define (getk) k)\n(set! k (+ k 1))\n(let ((k 0)) (getk))"),
    (None, lambda r: "(define (f x) (define y (* x 2)) (+ y 1))\n(f " + str(r.randint(0, 9)) + ")\ny"),
    (None, lambda r: r.choice(["car", "(lambda (x) x)", "(define q 1)", "(begin (define q 2) q)",
                               "(set! q (* q 7))", "(cons 1 (cons 2 (cons 3 '())))", "(cons 1 2)", "(list)",
                               "(cons '() '())", "(begin 1 2 3)", "-7", "'-", "(- 5)"])),
]


def gen_program(rng, n):
    used, forms = [], []
    for _ in range(n):
        lib, fn = rng.choice(SNIPPETS)
        for need in ([lib] + NEEDS.get(lib, []) if lib else []):
            for dep in NEEDS.get(need, []) + [need]:
                if dep not in used:
                    used.append(dep)
                    forms.append(LIB[dep])
        forms.append(fn(rng))
    return "\n".join(forms) + "\n"


def program(rng, n):
    while True:
        p = gen_program(rng, n)
        try:
            if solve(p):
                return p
        except Reject:
            pass


EX1 = """(define (fact n)
  (if (< n 2) 1 (* n (fact (- n 1)))))
(fact 10)
(define xs (cons 1 (cons '(2 three) 4)))
xs
(car (cdr xs))
"""

EX2 = """(define (make-counter)
  (let ((n 0))
    (lambda () (set! n (+ n 1)) n)))
(define c (make-counter))
(c)
(c)
(list (quotient -7 2) (remainder -7 2) ''a)
(if 0 'zero-is-true 'zero-is-false)
"""

EX3 = """(car '())
(undefined 1 2)
((lambda (x y) x) 1)
(5 6)
(quotient 1 0)
(+ 1 #t)
(define ok 1)
ok
car
"""


def public():
    return [EX1, EX2, EX3,
            "(define (fib n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))\n(fib 15)\n(list (fib 1) (fib 2) (fib 3))\n",
            "(define (adder n) (lambda (x) (+ x n)))\n(define add5 (adder 5))\n(add5 10)\n"
            "(define n 100)\n(add5 1)\n(cons 1 (cons 2 3))\n(list #t #f '())\n(- 3)\n(-)\n"]


def hidden(rng):
    cases = []
    for k in range(40):
        cases.append(program(rng, rng.choice([3, 8, 20]) if k < 37 else 200))
    return cases
