package main

import (
	"bufio"
	"fmt"
	"os"
	"slices"
)

func main() {
	in := bufio.NewReaderSize(os.Stdin, 1<<20)
	readSeq := func() []string {
		var n int
		fmt.Fscan(in, &n)
		seq := make([]string, n)
		for i := range seq {
			fmt.Fscan(in, &seq[i])
		}
		return seq
	}
	a := readSeq()
	b := readSeq()
	n, m := len(a), len(b)
	// V is stored shifted by off, so diagonal k lives at index k + off.
	off := min(n+m, 1000) + 1
	v := make([]int, 2*off+1)
	var trace [][]int
	for done := false; !done; {
		d := len(trace)
		trace = append(trace, slices.Clone(v))
		for k := -d; k <= d && !done; k += 2 {
			var x int
			if k == -d || (k != d && v[off+k-1] < v[off+k+1]) {
				x = v[off+k+1]
			} else {
				x = v[off+k-1] + 1
			}
			y := x - k
			for x < n && y < m && a[x] == b[y] {
				x, y = x+1, y+1
			}
			v[off+k] = x
			done = x >= n && y >= m
		}
	}
	var script []string
	x, y := n, m
	for d := len(trace) - 1; d > 0; d-- {
		t, k := trace[d], x-y
		down := k == -d || (k != d && t[off+k-1] < t[off+k+1])
		pk := k - 1
		if down {
			pk = k + 1
		}
		px := t[off+pk]
		py := px - pk
		start := px + 1
		if down {
			start = px
		}
		for x > start {
			x--
			script = append(script, "= "+a[x])
		}
		if down {
			script = append(script, "+ "+b[py])
		} else {
			script = append(script, "- "+a[px])
		}
		x, y = px, py
	}
	for x > 0 {
		x--
		script = append(script, "= "+a[x])
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	fmt.Fprintln(out, len(trace)-1)
	for i := len(script) - 1; i >= 0; i-- {
		fmt.Fprintln(out, script[i])
	}
}
