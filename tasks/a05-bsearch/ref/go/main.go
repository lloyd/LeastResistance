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
	n := next()
	a := make([]int, n)
	for i := range a {
		a[i] = next()
	}
	bound := func(x int, le bool) int {
		lo, hi := 0, n
		for lo < hi {
			m := (lo + hi) / 2
			if a[m] < x || (le && a[m] == x) {
				lo = m + 1
			} else {
				hi = m
			}
		}
		return lo
	}
	for q := next(); q > 0; q-- {
		x := next()
		fmt.Fprintln(out, bound(x, false), bound(x, true))
	}
}
