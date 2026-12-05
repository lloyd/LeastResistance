package main

import (
	"bufio"
	"container/heap"
	"os"
	"slices"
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
	succ, pred := make([][]int, n+1), make([][]int, n+1)
	deg := make([]int, n+1)
	for range m {
		u, v := next(), next()
		succ[u] = append(succ[u], v)
		pred[v] = append(pred[v], u)
		deg[v]++
	}
	h := &minHeap{}
	for v := 1; v <= n; v++ {
		if deg[v] == 0 {
			heap.Push(h, v)
		}
	}
	var order []int
	for h.Len() > 0 {
		u := heap.Pop(h).(int)
		order = append(order, u)
		for _, v := range succ[u] {
			deg[v]--
			if deg[v] == 0 {
				heap.Push(h, v)
			}
		}
	}
	word, list := "order", order
	if len(order) < n {
		// A vertex was removed exactly when its in-degree reached zero.
		x := 1
		for deg[x] == 0 {
			x++
		}
		pos := make([]int, n+1)
		for i := range pos {
			pos[i] = -1
		}
		var walk []int
		for pos[x] < 0 {
			pos[x] = len(walk)
			walk = append(walk, x)
			best := 0
			for _, p := range pred[x] {
				if deg[p] > 0 && (best == 0 || p < best) {
					best = p
				}
			}
			x = best
		}
		cyc := walk[pos[x]:]
		slices.Reverse(cyc)
		k := slices.Index(cyc, slices.Min(cyc))
		word, list = "cycle", slices.Concat(cyc[k:], cyc[:k])
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	out.WriteString(word)
	for _, v := range list {
		out.WriteByte(' ')
		out.WriteString(strconv.Itoa(v))
	}
	out.WriteByte('\n')
}
