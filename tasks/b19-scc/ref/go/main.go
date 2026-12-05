package main

import (
	"bufio"
	"container/heap"
	"os"
	"strconv"
)

type minHeap []int

func (h minHeap) Len() int           { return len(h) }
func (h minHeap) Less(i, j int) bool { return h[i] < h[j] }
func (h minHeap) Swap(i, j int)      { h[i], h[j] = h[j], h[i] }
func (h *minHeap) Push(x any)        { *h = append(*h, x.(int)) }
func (h *minHeap) Pop() any {
	old := *h
	x := old[len(old)-1]
	*h = old[:len(old)-1]
	return x
}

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
	adj := make([][]int, n+1)
	for range m {
		u, v := next(), next()
		adj[u] = append(adj[u], v)
	}
	idx, low, comp, it := make([]int, n+1), make([]int, n+1), make([]int, n+1), make([]int, n+1)
	onstk := make([]bool, n+1)
	var stk, cs []int
	counter, k := 0, 0
	visit := func(v int) {
		counter++
		idx[v], low[v] = counter, counter
		stk = append(stk, v)
		onstk[v] = true
		cs = append(cs, v)
	}
	for root := 1; root <= n; root++ {
		if idx[root] != 0 {
			continue
		}
		visit(root)
		for len(cs) > 0 {
			v := cs[len(cs)-1]
			if it[v] < len(adj[v]) {
				w := adj[v][it[v]]
				it[v]++
				if idx[w] == 0 {
					visit(w)
				} else if onstk[w] {
					low[v] = min(low[v], idx[w])
				}
				continue
			}
			cs = cs[:len(cs)-1]
			if len(cs) > 0 {
				p := cs[len(cs)-1]
				low[p] = min(low[p], low[v])
			}
			if low[v] == idx[v] {
				k++
				for {
					w := stk[len(stk)-1]
					stk = stk[:len(stk)-1]
					onstk[w] = false
					comp[w] = k
					if w == v {
						break
					}
				}
			}
		}
	}
	members, cadj := make([][]int, k+1), make([][]int, k+1)
	for v := 1; v <= n; v++ {
		members[comp[v]] = append(members[comp[v]], v)
	}
	stamp, deg := make([]int, k+1), make([]int, k+1)
	e := 0
	for a := 1; a <= k; a++ {
		for _, u := range members[a] {
			for _, v := range adj[u] {
				if b := comp[v]; b != a && stamp[b] != a {
					stamp[b] = a
					cadj[a] = append(cadj[a], b)
					deg[b]++
					e++
				}
			}
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	out.WriteString(strconv.Itoa(k) + " " + strconv.Itoa(e) + "\n")
	h := &minHeap{}
	for a := 1; a <= k; a++ {
		if deg[a] == 0 {
			heap.Push(h, members[a][0])
		}
	}
	for h.Len() > 0 {
		a := comp[heap.Pop(h).(int)]
		for j, v := range members[a] {
			if j > 0 {
				out.WriteByte(' ')
			}
			out.WriteString(strconv.Itoa(v))
		}
		out.WriteByte('\n')
		for _, b := range cadj[a] {
			deg[b]--
			if deg[b] == 0 {
				heap.Push(h, members[b][0])
			}
		}
	}
}
