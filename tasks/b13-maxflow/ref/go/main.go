package main

import (
	"bufio"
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
	n, m, s, t := next(), next(), next(), next()
	head := make([]int, n+1)
	for i := range head {
		head[i] = -1
	}
	var to, nxt, capa []int
	add := func(a, b, c int) {
		to, capa, nxt = append(to, b), append(capa, c), append(nxt, head[a])
		head[a] = len(to) - 1
	}
	eu, ev := make([]int, m), make([]int, m)
	for i := range m {
		eu[i], ev[i] = next(), next()
		add(eu[i], ev[i], next())
		add(ev[i], eu[i], 0)
	}
	level := make([]int, n+1)
	levels := func() bool {
		for i := range level {
			level[i] = -1
		}
		level[s] = 0
		q := []int{s}
		for len(q) > 0 {
			u := q[0]
			q = q[1:]
			for e := head[u]; e != -1; e = nxt[e] {
				if capa[e] > 0 && level[to[e]] < 0 {
					level[to[e]] = level[u] + 1
					q = append(q, to[e])
				}
			}
		}
		return level[t] >= 0
	}
	flow := 0
	var path []int
	for levels() {
		it := append([]int(nil), head...)
		for {
			path = path[:0]
			u := s
			for u != t {
				e := it[u]
				for e != -1 && !(capa[e] > 0 && level[to[e]] == level[u]+1) {
					e = nxt[e]
				}
				it[u] = e
				if e != -1 {
					path = append(path, e)
					u = to[e]
				} else if len(path) > 0 {
					// A dead end can never reach the sink in this phase.
					level[u] = -1
					u = to[path[len(path)-1]^1]
					path = path[:len(path)-1]
				} else {
					break
				}
			}
			if u != t {
				break
			}
			f := capa[path[0]]
			for _, e := range path {
				f = min(f, capa[e])
			}
			for _, e := range path {
				capa[e] -= f
				capa[e^1] += f
			}
			flow += f
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	out.WriteString("flow " + strconv.Itoa(flow) + "\nside")
	for v := 1; v <= n; v++ {
		if level[v] >= 0 {
			out.WriteString(" " + strconv.Itoa(v))
		}
	}
	out.WriteString("\ncut")
	for i := range m {
		if level[eu[i]] >= 0 && level[ev[i]] < 0 {
			out.WriteString(" " + strconv.Itoa(i+1))
		}
	}
	out.WriteByte('\n')
}
