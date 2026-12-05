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
	s, mn, mx := 0, 1<<62, -1<<62
	for i := 0; i < n; i++ {
		x := next()
		s += x
		mn, mx = min(mn, x), max(mx, x)
	}
	abs := s
	if s < 0 {
		abs = -s
	}
	r := (200*abs + n) / (2 * n)
	sign := ""
	if s < 0 && r > 0 {
		sign = "-"
	}
	fmt.Fprintf(out, "sum %d\nmin %d\nmax %d\nmean %s%d.%02d\n", s, mn, mx, sign, r/100, r%100)
}
