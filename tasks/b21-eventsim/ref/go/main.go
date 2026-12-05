package main

import (
	"bufio"
	"container/heap"
	"fmt"
	"os"
)

type event struct {
	time, seq    int64
	cust, server int
}

type events []event

func (h events) Len() int { return len(h) }
func (h events) Less(i, j int) bool {
	return h[i].time < h[j].time || h[i].time == h[j].time && h[i].seq < h[j].seq
}
func (h events) Swap(i, j int) { h[i], h[j] = h[j], h[i] }
func (h *events) Push(x any)   { *h = append(*h, x.(event)) }
func (h *events) Pop() any {
	old := *h
	e := old[len(old)-1]
	*h = old[:len(old)-1]
	return e
}

func gcd(a, b int64) int64 {
	for b != 0 {
		a, b = b, a%b
	}
	return a
}

func frac(a, b int64) string {
	g := gcd(a, b)
	return fmt.Sprintf("%d/%d", a/g, b/g)
}

func main() {
	var n, c, k int
	var amax, smax, state uint64
	fmt.Scan(&n, &c, &k, &amax, &smax, &state)
	next := func() uint64 {
		state += 0x9E3779B97F4A7C15
		z := state
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
		z = (z ^ (z >> 27)) * 0x94D049BB133111EB
		return z ^ (z >> 31)
	}
	arr, svc := make([]int64, n+2), make([]int64, n+2)
	for i := 1; i <= n; i++ {
		arr[i] = arr[i-1] + int64(next()%amax)
		svc[i] = 1 + int64(next()%smax)
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	h := &events{}
	var seq, now, waitTotal, waitMax int64
	schedule := func(t int64, i, s int) {
		heap.Push(h, event{t, seq, i, s})
		seq++
	}
	served, busy, idle := make([]int, c+1), make([]int64, c+1), make([]bool, c+1)
	for s := range idle {
		idle[s] = true
	}
	var queue []int
	qmax, rejected := 0, 0
	start := func(i, s int) {
		fmt.Fprintf(out, "%d start %d %d\n", now, i, s)
		idle[s] = false
		served[s]++
		busy[s] += svc[i]
		waitTotal += now - arr[i]
		waitMax = max(waitMax, now-arr[i])
		schedule(now+svc[i], i, s)
	}
	schedule(arr[1], 1, 0)
	for h.Len() > 0 {
		e := heap.Pop(h).(event)
		now = e.time
		if e.server > 0 {
			fmt.Fprintf(out, "%d depart %d %d\n", now, e.cust, e.server)
			idle[e.server] = true
			if len(queue) > 0 {
				j := queue[0]
				queue = queue[1:]
				start(j, e.server)
			}
			continue
		}
		fmt.Fprintf(out, "%d arrive %d\n", now, e.cust)
		if e.cust < n {
			schedule(arr[e.cust+1], e.cust+1, 0)
		}
		s := 1
		for s <= c && !idle[s] {
			s++
		}
		switch {
		case s <= c:
			start(e.cust, s)
		case len(queue) < k:
			queue = append(queue, e.cust)
			qmax = max(qmax, len(queue))
			fmt.Fprintf(out, "%d queue %d\n", now, e.cust)
		default:
			rejected++
			fmt.Fprintf(out, "%d reject %d\n", now, e.cust)
		}
	}
	x := 0
	for _, v := range served {
		x += v
	}
	fmt.Fprintf(out, "served %d rejected %d\n", x, rejected)
	fmt.Fprintf(out, "wait total %d max %d mean %s\n", waitTotal, waitMax, frac(waitTotal, int64(x)))
	fmt.Fprintf(out, "queue max %d\nend %d\n", qmax, now)
	for s := 1; s <= c; s++ {
		fmt.Fprintf(out, "server %d served %d busy %d utilization %s\n", s, served[s], busy[s], frac(busy[s], now))
	}
}
