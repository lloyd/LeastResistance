package main

import (
	"bufio"
	"fmt"
	"math"
	"os"
	"strconv"
	"strings"
)

type syntaxFail string

// calc evaluates while parsing: post-order evaluation is the order in which
// the recursive descent finishes each node. The first evaluation error is
// kept, but parsing goes on because a later syntax error wins over it.
type calc struct {
	s        string
	i, col   int
	tok, err string
}

func isDigit(c byte) bool { return c >= '0' && c <= '9' }

func (c *calc) advance() {
	for c.i < len(c.s) && c.s[c.i] == ' ' {
		c.i++
	}
	j := min(c.i+1, len(c.s))
	if c.i < len(c.s) && isDigit(c.s[c.i]) {
		for j < len(c.s) && isDigit(c.s[j]) {
			j++
		}
	}
	c.col, c.tok, c.i = c.i+1, c.s[c.i:j], j
}

func (c *calc) at(ops string) bool { return len(c.tok) == 1 && strings.Contains(ops, c.tok) }

func (c *calc) unexpected() {
	what := "end of input"
	if c.tok != "" {
		what = "'" + c.tok + "'"
	}
	panic(syntaxFail(fmt.Sprintf("error at %d: unexpected %s", c.col, what)))
}

func (c *calc) bad(col int, msg string) int64 {
	if c.err == "" {
		c.err = fmt.Sprintf("error at %d: %s", col, msg)
	}
	return 0
}

func (c *calc) fit(v int64, ok bool, col int) int64 {
	if !ok {
		return c.bad(col, "overflow")
	}
	return v
}

func mul(a, b int64) (int64, bool) {
	r := a * b
	return r, a == 0 || (r/a == b && !(a == -1 && b == math.MinInt64))
}

func (c *calc) expr() int64 {
	a := c.term()
	for c.at("+-") {
		op, col := c.tok, c.col
		c.advance()
		b := c.term()
		if op == "+" {
			r := a + b
			a = c.fit(r, (a >= 0) != (b >= 0) || (r >= 0) == (a >= 0), col)
		} else {
			r := a - b
			a = c.fit(r, (a >= 0) == (b >= 0) || (r >= 0) == (a >= 0), col)
		}
	}
	return a
}

func (c *calc) term() int64 {
	a := c.unary()
	for c.at("*/%") {
		op, col := c.tok, c.col
		c.advance()
		b := c.unary()
		switch {
		case op == "*":
			r, ok := mul(a, b)
			a = c.fit(r, ok, col)
		case b == 0:
			a = c.bad(col, "division by zero")
		case op == "/":
			a = c.fit(a/b, !(a == math.MinInt64 && b == -1), col)
		default:
			a %= b
		}
	}
	return a
}

func (c *calc) unary() int64 {
	if c.at("-") {
		col := c.col
		c.advance()
		a := c.unary()
		return c.fit(-a, a != math.MinInt64, col)
	}
	a := c.primary()
	if !c.at("^") {
		return a
	}
	col := c.col
	c.advance()
	b := c.unary()
	if b < 0 {
		return c.bad(col, "negative exponent")
	}
	if b >= 64 {
		if a < -1 || a > 1 {
			return c.bad(col, "overflow")
		}
		b = 62 + b%2
	}
	r := int64(1)
	for ; b > 0; b-- {
		var ok bool
		if r, ok = mul(r, a); !ok {
			return c.bad(col, "overflow")
		}
	}
	return r
}

func (c *calc) primary() int64 {
	if c.tok != "" && isDigit(c.tok[0]) {
		v, err := strconv.ParseInt(c.tok, 10, 64)
		if err != nil {
			panic(syntaxFail(fmt.Sprintf("error at %d: number too large", c.col)))
		}
		c.advance()
		return v
	}
	if !c.at("(") {
		c.unexpected()
	}
	c.advance()
	v := c.expr()
	if !c.at(")") {
		c.unexpected()
	}
	c.advance()
	return v
}

func evaluate(s string) (out string) {
	defer func() {
		if r := recover(); r != nil {
			out = string(r.(syntaxFail))
		}
	}()
	c := &calc{s: s}
	c.advance()
	v := c.expr()
	if c.tok != "" {
		c.unexpected()
	}
	if c.err != "" {
		return c.err
	}
	return strconv.FormatInt(v, 10)
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	n, _ := strconv.Atoi(sc.Text())
	for ; n > 0 && sc.Scan(); n-- {
		fmt.Fprintln(out, evaluate(sc.Text()))
	}
}
