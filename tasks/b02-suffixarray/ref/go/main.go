package main

import (
	"bufio"
	"fmt"
	"os"
	"sort"
	"strconv"
)

func main() {
	var n int
	var s string
	in := bufio.NewReader(os.Stdin)
	fmt.Fscan(in, &n, &s)
	sa, rank, key, lcp := make([]int, n), make([]int, n), make([]int, n), make([]int, n)
	for i := range n {
		sa[i], rank[i] = i, int(s[i])
	}
	for k := 1; ; k *= 2 {
		// Byte values reach 122, so the multiplier must exceed both n and 123.
		for i := range n {
			key[i] = rank[i] * (n + 128)
			if i+k < n {
				key[i] += rank[i+k] + 1
			}
		}
		sort.Slice(sa, func(a, b int) bool { return key[sa[a]] < key[sa[b]] })
		rank[sa[0]] = 0
		for i := 1; i < n; i++ {
			rank[sa[i]] = rank[sa[i-1]]
			if key[sa[i]] != key[sa[i-1]] {
				rank[sa[i]]++
			}
		}
		if rank[sa[n-1]] == n-1 {
			break
		}
	}
	distinct := n * (n + 1) / 2
	for i, h := 0, 0; i < n; i++ {
		if rank[i] == 0 {
			h = 0
			continue
		}
		j := sa[rank[i]-1]
		for i+h < n && j+h < n && s[i+h] == s[j+h] {
			h++
		}
		lcp[rank[i]] = h
		distinct -= h
		if h > 0 {
			h--
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	fmt.Fprintln(out, distinct)
	for _, a := range [][]int{sa, lcp} {
		for i, x := range a {
			if i > 0 {
				out.WriteByte(' ')
			}
			out.WriteString(strconv.Itoa(x))
		}
		out.WriteByte('\n')
	}
}
