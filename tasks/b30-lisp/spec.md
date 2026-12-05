# A small Lisp interpreter

Write an interpreter for a small Lisp and run the program given on stdin, printing the value of each top-level form.

## Syntax

The program is a sequence of forms separated by spaces and newlines.

- The tokens are `(`, `)`, `'` and atoms. An atom is a maximal run of characters other than space, newline, `(`, `)` and `'`.
- An atom of an optional `-` followed by one or more digits is an integer. The atoms `#t` and `#f` are the booleans true and false. Every other atom is a symbol. Symbols are case-sensitive and may contain characters such as `?`, `!`, `-`, `+`, `*`, `<`, `>` and `=`.
- `( x1 ... xn )` reads as the list of the forms `x1` to `xn`; `()` is the empty list. There is no dotted-pair syntax in programs: the atom `.` never appears.
- `'x` reads as the list `(quote x)`.

## Values

- integers (every integer a program reads or computes has absolute value at most 10^15),
- symbols,
- the booleans `#t` and `#f`,
- the empty list,
- pairs, each with a `car` and a `cdr`; a list is a chain of pairs whose last `cdr` is the empty list,
- procedures: built-in ones and closures made by `lambda`.

## Evaluation

An **environment** is a chain of frames, each mapping symbols to values. The global frame holds the built-in procedures. Looking up a symbol finds its binding in the nearest frame that has one; if none has, the error is `unbound symbol: <name>`.

- An integer, a boolean or the empty list evaluates to itself. A symbol evaluates to its binding.
- A list whose first element is one of the symbols below is a **special form**. Programs never bind these symbols, and special forms are always well formed.
  - `(quote x)`: the value is `x`, unevaluated.
  - `(if c t e)`: evaluate `c`; if its value is anything other than `#f` (so `0` and `()` count as true), evaluate `t`, otherwise `e`. The value is that of the branch evaluated.
  - `(define name e)`: evaluate `e` and bind `name` to its value in the innermost frame of the current environment, replacing any binding of `name` in that frame. The value of the form is the symbol `name`.
  - `(define (name p1 ... pn) body1 ... bodyk)`: the same as `(define name (lambda (p1 ... pn) body1 ... bodyk))`.
  - `(set! name e)`: evaluate `e`, then change the binding of `name` in the nearest frame that has one (or fail with `unbound symbol: <name>`). The value is the new value.
  - `(lambda (p1 ... pn) body1 ... bodyk)`, `k ≥ 1`, with distinct parameter symbols: a closure that remembers the current environment.
  - `(let ((n1 e1) ... (nm em)) body1 ... bodyk)`, `k ≥ 1`: evaluate `e1` to `em` in order in the current environment, then evaluate the bodies in order in a new frame on top of the current environment that binds `n1` to `nm` (all distinct). The value is that of the last body.
  - `(begin e1 ... ek)`, `k ≥ 1`: evaluate in order in the current environment; the value is that of `ek`.
- Any other non-empty list `(f a1 ... an)` is an **application**: evaluate `f`, then `a1` to `an` from left to right, then apply the value of `f` to the argument values:
  - if it is not a procedure: the error `not a procedure`;
  - a closure: if `n` differs from its number of parameters, the error `wrong number of arguments`; otherwise evaluate its bodies in order in a new frame, on top of the environment the closure remembers, that binds the parameters to the arguments. The value is that of the last body.
  - a built-in procedure: first check the number of arguments (`wrong number of arguments`), then the types (`type error`), as listed below.

Applications of closures are nested at most 100 deep at any moment.

## Built-in procedures

| Name | Arguments | Value |
|---|---|---|
| `+`, `*` | any number of integers | the sum or product (0 and 1 with no arguments) |
| `-` | one or more integers | with one, its negation; otherwise the first minus each of the rest, left to right |
| `quotient` | two integers | the quotient truncated toward zero; `division by zero` if the second is 0 |
| `remainder` | two integers | `a - b * (quotient a b)`, the sign following `a`; `division by zero` if `b` is 0 |
| `=`, `<`, `>` | two integers | `#t` or `#f` |
| `cons` | two values | a new pair |
| `car`, `cdr` | one pair | its `car` or `cdr` |
| `list` | any number of values | a new list of them |
| `null?` | one value | `#t` if it is the empty list, otherwise `#f` |
| `pair?` | one value | `#t` if it is a pair, otherwise `#f` |
| `not` | one value | `#t` if it is `#f`, otherwise `#f` |

An argument of the wrong type (a non-integer to an arithmetic or comparison procedure, a non-pair to `car` or `cdr`) is a `type error`. For `quotient` and `remainder` the type check of both arguments comes before the zero check.

## Printing

- an integer in decimal, a symbol as its name, a boolean as `#t` or `#f`, the empty list as `()`;
- a pair as `(`, then the `car`s along its chain of `cdr`s separated by single spaces, then, if the chain ends in something other than the empty list, ` . ` and that value, then `)`. So `(cons 1 (cons 2 3))` prints as `(1 2 . 3)` and `'(quote a)` as `(quote a)`;
- any procedure as `#<procedure>`.

## Input

A program of at most 20000 characters, its forms complete and its parentheses balanced.

## Output

Evaluate the top-level forms in order in the global environment. For each:

- if evaluating it raises an error, print `error: <message>` and go on with the next form; anything the form defined or changed before the error stays;
- otherwise, if it is a `define` form, print nothing;
- otherwise print its value.

The error messages are exactly `unbound symbol: <name>`, `not a procedure`, `wrong number of arguments`, `type error` and `division by zero`.

## Examples

### Example 1

Input:
```
(define (fact n)
  (if (< n 2) 1 (* n (fact (- n 1)))))
(fact 10)
(define xs (cons 1 (cons '(2 three) 4)))
xs
(car (cdr xs))
```

Output:
```
3628800
(1 (2 three) . 4)
(2 three)
```

### Example 2

Input:
```
(define (make-counter)
  (let ((n 0))
    (lambda () (set! n (+ n 1)) n)))
(define c (make-counter))
(c)
(c)
(list (quotient -7 2) (remainder -7 2) ''a)
(if 0 'zero-is-true 'zero-is-false)
```

Output:
```
1
2
(-3 -1 (quote a))
zero-is-true
```

### Example 3

Input:
```
(car '())
(undefined 1 2)
((lambda (x y) x) 1)
(5 6)
(quotient 1 0)
(+ 1 #t)
(define ok 1)
ok
car
```

Output:
```
error: type error
error: unbound symbol: undefined
error: wrong number of arguments
error: not a procedure
error: division by zero
error: type error
1
#<procedure>
```
