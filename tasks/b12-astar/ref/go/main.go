package main

import (
	"bufio"
	"container/heap"
	"fmt"
	"os"
	"slices"
	"strconv"
	"strings"
)

type key struct{ f, h, x int }

type minHeap []key

func (q minHeap) Len() int { return len(q) }
func (q minHeap) Less(i, j int) bool {
	a, b := q[i], q[j]
	if a.f != b.f {
		return a.f < b.f
	}
	if a.h != b.h {
		return a.h < b.h
	}
	return a.x < b.x
}
func (q minHeap) Swap(i, j int) { q[i], q[j] = q[j], q[i] }
func (q *minHeap) Push(v any)   { *q = append(*q, v.(key)) }
func (q *minHeap) Pop() any {
	old := *q
	v := old[len(old)-1]
	*q = old[:len(old)-1]
	return v
}

func abs(x int) int {
	if x < 0 {
		return -x
	}
	return x
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<26)
	sc.Split(bufio.ScanWords)
	sc.Scan()
	rows, _ := strconv.Atoi(sc.Text())
	sc.Scan()
	cols, _ := strconv.Atoi(sc.Text())
	var sb strings.Builder
	for range rows {
		sc.Scan()
		sb.WriteString(sc.Text())
	}
	grid := sb.String()
	start, goal := strings.IndexByte(grid, 'S'), strings.IndexByte(grid, 'G')
	h := func(x int) int { return abs(x/cols-goal/cols) + abs(x%cols-goal%cols) }
	g, parent := make([]int, len(grid)), make([]int, len(grid))
	for i := range g {
		g[i] = 1 << 62
	}
	closed := make([]bool, len(grid))
	g[start] = 0
	open := &minHeap{{h(start), h(start), start}}
	expanded := 0
	for open.Len() > 0 {
		k := heap.Pop(open).(key)
		x := k.x
		if closed[x] || k.f-k.h != g[x] {
			continue
		}
		closed[x] = true
		expanded++
		if x == goal {
			break
		}
		r, c := x/cols, x%cols
		for _, nb := range [][2]int{{x - cols, r}, {x + cols, rows - 1 - r}, {x - 1, c}, {x + 1, cols - 1 - c}} {
			y := nb[0]
			if nb[1] == 0 || grid[y] == '#' || closed[y] {
				continue
			}
			cost := 1
			if grid[y] >= '1' && grid[y] <= '9' {
				cost = int(grid[y] - '0')
			}
			if ng := g[x] + cost; ng < g[y] {
				g[y], parent[y] = ng, x
				heap.Push(open, key{ng + h(y), h(y), y})
			}
		}
	}
	if !closed[goal] {
		fmt.Printf("unreachable\nexpanded %d\n", expanded)
		return
	}
	var path []byte
	for y := goal; y != start; y = parent[y] {
		switch y - parent[y] {
		case -cols:
			path = append(path, 'U')
		case cols:
			path = append(path, 'D')
		case -1:
			path = append(path, 'L')
		default:
			path = append(path, 'R')
		}
	}
	slices.Reverse(path)
	fmt.Printf("cost %d\nexpanded %d\npath %s\n", g[goal], expanded, path)
}
