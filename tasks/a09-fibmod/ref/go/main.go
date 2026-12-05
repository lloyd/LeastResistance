package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<26)
	sc.Split(bufio.ScanWords)
	next := func() int {
		sc.Scan()
		v, _ := strconv.Atoi(sc.Text())
		return v
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	var fib func(n, p uint64) (uint64, uint64)
	fib = func(n, p uint64) (uint64, uint64) {
		if n == 0 {
			return 0, 1
		}
		a, b := fib(n>>1, p)
		c := a * ((2*b + p - a) % p) % p
		e := (a*a + b*b) % p
		if n&1 == 1 {
			return e, (c + e) % p
		}
		return c, e
	}
	for q := next(); q > 0; q-- {
		n, p := next(), next()
		f, _ := fib(uint64(n), uint64(p))
		fmt.Fprintln(out, f)
	}
}
