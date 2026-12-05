package main

import (
	"bufio"
	"container/heap"
	"math"
	"os"
	"strconv"
)

const mod = 1_000_000_007

type item struct{ d, v int }

type minHeap []item

func (h minHeap) Len() int           { return len(h) }
func (h minHeap) Less(i, j int) bool { return h[i].d < h[j].d }
func (h minHeap) Swap(i, j int)      { h[i], h[j] = h[j], h[i] }
func (h *minHeap) Push(x any)        { *h = append(*h, x.(item)) }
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
	n, m, s := next(), next(), next()
	type edge struct{ v, w int }
	adj := make([][]edge, n+1)
	for range m {
		u, v, w := next(), next(), next()
		adj[u] = append(adj[u], edge{v, w})
	}
	dist, ways := make([]int, n+1), make([]int, n+1)
	for i := range dist {
		dist[i] = math.MaxInt64 / 2
	}
	dist[s], ways[s] = 0, 1
	h := &minHeap{{0, s}}
	for h.Len() > 0 {
		it := heap.Pop(h).(item)
		u := it.v
		if it.d > dist[u] {
			continue
		}
		for _, e := range adj[u] {
			nd := it.d + e.w
			if nd < dist[e.v] {
				dist[e.v], ways[e.v] = nd, ways[u]
				heap.Push(h, item{nd, e.v})
			} else if nd == dist[e.v] {
				ways[e.v] = (ways[e.v] + ways[u]) % mod
			}
		}
	}
	pred := make([]int, n+1)
	for u := n; u >= 1; u-- {
		for _, e := range adj[u] {
			if dist[u]+e.w == dist[e.v] {
				pred[e.v] = u
			}
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	var path []int
	for q := next(); q > 0; q-- {
		x := next()
		if dist[x] == math.MaxInt64/2 {
			out.WriteString("unreachable\n")
			continue
		}
		path = path[:0]
		for y := x; y != s; y = pred[y] {
			path = append(path, y)
		}
		out.WriteString(strconv.Itoa(dist[x]) + " " + strconv.Itoa(ways[x]) + " " + strconv.Itoa(s))
		for i := len(path) - 1; i >= 0; i-- {
			out.WriteString(" " + strconv.Itoa(path[i]))
		}
		out.WriteByte('\n')
	}
}
