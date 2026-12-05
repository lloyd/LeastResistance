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
	sc.Split(bufio.ScanWords)
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	out := bufio.NewWriterSize(os.Stdout, 1<<16)
	defer out.Flush()

	// A sorted slice would shift up to half a million entries on every add;
	// two heaps make each command O(log n). low stores negated values, so it
	// acts as a max-heap holding the smaller ceil(m/2) values, its top the median.
	low, high := &minHeap{}, &minHeap{}
	for range q {
		sc.Scan()
		t := sc.Bytes()
		if t[0] == '?' {
			out.WriteString(strconv.Itoa(-(*low)[0]))
			out.WriteByte('\n')
			continue
		}
		if t[0] == '-' {
			heap.Pop(low)
		} else {
			x, _ := strconv.Atoi(string(t))
			if low.Len() > 0 && x > -(*low)[0] {
				heap.Push(high, x)
			} else {
				heap.Push(low, -x)
			}
		}
		if low.Len() > high.Len()+1 {
			heap.Push(high, -heap.Pop(low).(int))
		} else if low.Len() < high.Len() {
			heap.Push(low, -heap.Pop(high).(int))
		}
	}
}
