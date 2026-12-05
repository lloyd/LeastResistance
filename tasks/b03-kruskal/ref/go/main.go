package main

import (
	"bufio"
	"cmp"
	"os"
	"slices"
	"strconv"
)

type edge struct{ w, i, u, v int }

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<26)
	sc.Split(bufio.ScanWords)
	next := func() int {
		sc.Scan()
		v, _ := strconv.Atoi(sc.Text())
		return v
	}
	n, m := next(), next()
	edges := make([]edge, m)
	for i := range edges {
		u, v, w := next(), next(), next()
		edges[i] = edge{w, i + 1, u, v}
	}
	slices.SortFunc(edges, func(a, b edge) int { return cmp.Or(cmp.Compare(a.w, b.w), cmp.Compare(a.i, b.i)) })
	parent, size := make([]int, n+1), make([]int, n+1)
	for v := range parent {
		parent[v], size[v] = v, 1
	}
	find := func(x int) int {
		r := x
		for parent[r] != r {
			r = parent[r]
		}
		for parent[x] != r {
			parent[x], x = r, parent[x]
		}
		return r
	}
	total := 0
	var chosen []int
	for _, e := range edges {
		a, b := find(e.u), find(e.v)
		if a == b {
			continue
		}
		if size[a] < size[b] || (size[a] == size[b] && a > b) {
			a, b = b, a
		}
		parent[b] = a
		size[a] += size[b]
		total += e.w
		chosen = append(chosen, e.i)
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	out.WriteString("weight " + strconv.Itoa(total) + "\ncomponents " + strconv.Itoa(n-len(chosen)) + "\nedges")
	for _, i := range chosen {
		out.WriteString(" " + strconv.Itoa(i))
	}
	out.WriteString("\nparent")
	for _, p := range parent[1:] {
		out.WriteString(" " + strconv.Itoa(p))
	}
	out.WriteByte('\n')
}
