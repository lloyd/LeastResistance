package main

import (
	"bufio"
	"fmt"
	"io"
	"os"
	"regexp"
	"strconv"
	"strings"
)

type value any

type symbol struct{ name string }

type pair struct{ car, cdr value }

type empty struct{}

type lambda struct {
	params []value
	body   []value
	env    *env
}

type builtin struct {
	fn     func([]value) value
	lo, hi int
}

type env struct {
	vars   map[value]value
	parent *env
}

type lispError string

var (
	nilList = &empty{}
	symbols = map[string]*symbol{}
)

func sym(name string) *symbol {
	if symbols[name] == nil {
		symbols[name] = &symbol{name}
	}
	return symbols[name]
}

var quoteS, ifS, defineS, setS, lambdaS, letS, beginS = sym("quote"), sym("if"), sym("define"), sym("set!"),
	sym("lambda"), sym("let"), sym("begin")

func fail(msg string) { panic(lispError(msg)) }

func newEnv(parent *env) *env { return &env{map[value]value{}, parent} }

func (e *env) find(s *symbol) *env {
	for ; e != nil; e = e.parent {
		if _, ok := e.vars[s]; ok {
			return e
		}
	}
	fail("unbound symbol: " + s.name)
	return nil
}

func fromList(items []value) value {
	var out value = nilList
	for i := len(items) - 1; i >= 0; i-- {
		out = &pair{items[i], out}
	}
	return out
}

func toList(x value) []value {
	var out []value
	for p, ok := x.(*pair); ok; p, ok = p.cdr.(*pair) {
		out = append(out, p.car)
	}
	return out
}

var intRe = regexp.MustCompile(`^-?[0-9]+$`)

func read(toks []string, pos *int) value {
	t := toks[*pos]
	*pos++
	switch {
	case t == "(":
		var items []value
		for toks[*pos] != ")" {
			items = append(items, read(toks, pos))
		}
		*pos++
		return fromList(items)
	case t == "'":
		return fromList([]value{quoteS, read(toks, pos)})
	case intRe.MatchString(t):
		n, _ := strconv.ParseInt(t, 10, 64)
		return n
	case t == "#t" || t == "#f":
		return t == "#t"
	}
	return sym(t)
}

func show(x value) string {
	switch v := x.(type) {
	case int64:
		return strconv.FormatInt(v, 10)
	case bool:
		if v {
			return "#t"
		}
		return "#f"
	case *symbol:
		return v.name
	case *empty:
		return "()"
	case *pair:
		var parts []string
		var rest value = v
		for p, ok := v, true; ok; p, ok = rest.(*pair) {
			parts = append(parts, show(p.car))
			rest = p.cdr
		}
		if rest != nilList {
			parts = append(parts, ".", show(rest))
		}
		return "(" + strings.Join(parts, " ") + ")"
	}
	return "#<procedure>"
}

func ints(xs []value) []int64 {
	out := make([]int64, len(xs))
	for i, x := range xs {
		n, ok := x.(int64)
		if !ok {
			fail("type error")
		}
		out[i] = n
	}
	return out
}

func quotient(xs []value) int64 {
	n := ints(xs)
	if n[1] == 0 {
		fail("division by zero")
	}
	return n[0] / n[1]
}

func asPair(x value) *pair {
	p, ok := x.(*pair)
	if !ok {
		fail("type error")
	}
	return p
}

const many = 1 << 30

var global = newEnv(nil)

func init() {
	for name, b := range map[string]*builtin{
		"+": {func(xs []value) value {
			var s int64
			for _, n := range ints(xs) {
				s += n
			}
			return s
		}, 0, many},
		"*": {func(xs []value) value {
			var p int64 = 1
			for _, n := range ints(xs) {
				p *= n
			}
			return p
		}, 0, many},
		"-": {func(xs []value) value {
			n := ints(xs)
			if len(n) == 1 {
				return -n[0]
			}
			d := n[0]
			for _, m := range n[1:] {
				d -= m
			}
			return d
		}, 1, many},
		"quotient":  {func(xs []value) value { return quotient(xs) }, 2, 2},
		"remainder": {func(xs []value) value { q := quotient(xs); return xs[0].(int64) - xs[1].(int64)*q }, 2, 2},
		"=":         {func(xs []value) value { n := ints(xs); return n[0] == n[1] }, 2, 2},
		"<":         {func(xs []value) value { n := ints(xs); return n[0] < n[1] }, 2, 2},
		">":         {func(xs []value) value { n := ints(xs); return n[0] > n[1] }, 2, 2},
		"cons":      {func(xs []value) value { return &pair{xs[0], xs[1]} }, 2, 2},
		"car":       {func(xs []value) value { return asPair(xs[0]).car }, 1, 1},
		"cdr":       {func(xs []value) value { return asPair(xs[0]).cdr }, 1, 1},
		"list":      {fromList, 0, many},
		"null?":     {func(xs []value) value { return xs[0] == nilList }, 1, 1},
		"pair?":     {func(xs []value) value { _, ok := xs[0].(*pair); return ok }, 1, 1},
		"not":       {func(xs []value) value { return xs[0] == false }, 1, 1},
	} {
		global.vars[sym(name)] = b
	}
}

func run(forms []value, e *env) value {
	var v value
	for _, f := range forms {
		v = eval(f, e)
	}
	return v
}

func eval(x value, e *env) value {
	switch v := x.(type) {
	case *symbol:
		return e.find(v).vars[v]
	case *pair:
	default:
		return x
	}
	head, args := x.(*pair).car, toList(x.(*pair).cdr)
	switch head {
	case quoteS:
		return args[0]
	case ifS:
		if eval(args[0], e) != false {
			return eval(args[1], e)
		}
		return eval(args[2], e)
	case defineS:
		if p, ok := args[0].(*pair); ok {
			e.vars[p.car] = &lambda{toList(p.cdr), args[1:], e}
			return p.car
		}
		e.vars[args[0]] = eval(args[1], e)
		return args[0]
	case setS:
		v := eval(args[1], e)
		e.find(args[0].(*symbol)).vars[args[0]] = v
		return v
	case lambdaS:
		return &lambda{toList(args[0]), args[1:], e}
	case letS:
		frame := newEnv(e)
		for _, b := range toList(args[0]) {
			p := b.(*pair)
			frame.vars[p.car] = eval(p.cdr.(*pair).car, e)
		}
		return run(args[1:], frame)
	case beginS:
		return run(args, e)
	}
	f := eval(head, e)
	vals := make([]value, len(args))
	for i, a := range args {
		vals[i] = eval(a, e)
	}
	switch f := f.(type) {
	case *builtin:
		if len(vals) < f.lo || len(vals) > f.hi {
			fail("wrong number of arguments")
		}
		return f.fn(vals)
	case *lambda:
		if len(vals) != len(f.params) {
			fail("wrong number of arguments")
		}
		frame := newEnv(f.env)
		for i, p := range f.params {
			frame.vars[p] = vals[i]
		}
		return run(f.body, frame)
	}
	fail("not a procedure")
	return nil
}

func evalTop(form value) (line string, print bool) {
	defer func() {
		if r := recover(); r != nil {
			msg, ok := r.(lispError)
			if !ok {
				panic(r)
			}
			line, print = "error: "+string(msg), true
		}
	}()
	v := eval(form, global)
	if p, ok := form.(*pair); ok && p.car == defineS {
		return "", false
	}
	return show(v), true
}

func main() {
	src, _ := io.ReadAll(os.Stdin)
	toks := regexp.MustCompile(`[()']|[^\s()']+`).FindAllString(string(src), -1)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for pos := 0; pos < len(toks); {
		if line, ok := evalTop(read(toks, &pos)); ok {
			fmt.Fprintln(out, line)
		}
	}
}
