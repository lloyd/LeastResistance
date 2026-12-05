package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

type frac struct{ n, d int64 }

func gcd(a, b int64) int64 {
	if a < 0 {
		a = -a
	}
	for b != 0 {
		a, b = b, a%b
	}
	return a
}

func floordiv(a, b int64) int64 {
	q := a / b
	if a%b != 0 && (a < 0) != (b < 0) {
		q--
	}
	return q
}

func parse(s string) frac {
	ns, ds, _ := strings.Cut(s, "/")
	n, _ := strconv.ParseInt(ns, 10, 64)
	d, _ := strconv.ParseInt(ds, 10, 64)
	g := gcd(n, d)
	if g < 0 {
		g = -g
	}
	if d < 0 {
		return frac{-n / g, -d / g}
	}
	return frac{n / g, d / g}
}

func add(x, y frac) frac {
	g := gcd(x.d, y.d)
	t := x.n*(y.d/g) + y.n*(x.d/g)
	h := gcd(t, g)
	return frac{t / h, x.d / g * (y.d / h)}
}

func mul(x, y frac) frac {
	g1, g2 := gcd(x.n, y.d), gcd(y.n, x.d)
	return frac{x.n / g1 * (y.n / g2), x.d / g2 * (y.d / g1)}
}

func run(f []string) string {
	x := parse(f[1])
	switch f[0] {
	case "floor":
		return strconv.FormatInt(floordiv(x.n, x.d), 10)
	case "cf":
		var sb strings.Builder
		for k := 0; x.d != 0; k++ {
			q := floordiv(x.n, x.d)
			sb.WriteString([]string{"[", "; ", ", "}[min(k, 2)])
			sb.WriteString(strconv.FormatInt(q, 10))
			x = frac{x.d, x.n - q*x.d}
		}
		return sb.String() + "]"
	}
	y := parse(f[2])
	var r frac
	switch f[0] {
	case "div":
		if y.n == 0 {
			return "division by zero"
		}
		if y.n < 0 {
			y = frac{-y.d, -y.n}
		} else {
			y = frac{y.d, y.n}
		}
		r = mul(x, y)
	case "mul":
		r = mul(x, y)
	case "add":
		r = add(x, y)
	default:
		r = add(x, frac{-y.n, y.d})
	}
	if f[0] != "cmp" {
		return strconv.FormatInt(r.n, 10) + "/" + strconv.FormatInt(r.d, 10)
	}
	switch {
	case r.n < 0:
		return "<"
	case r.n > 0:
		return ">"
	}
	return "="
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	for ; q > 0 && sc.Scan(); q-- {
		out.WriteString(run(strings.Fields(sc.Text())) + "\n")
	}
}
