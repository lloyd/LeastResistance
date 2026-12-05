package main

import (
	"bufio"
	"os"
	"strconv"
)

const maxLevel = 8

type node struct {
	key  int
	next []int
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Split(bufio.ScanWords)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	state, _ := strconv.ParseUint(sc.Text(), 10, 64)
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	draw := func() uint64 {
		state += 0x9E3779B97F4A7C15
		z := state
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
		z = (z ^ (z >> 27)) * 0x94D049BB133111EB
		return z ^ (z >> 31)
	}
	// Node 0 is the head; a link to 0 marks the end of a list.
	nodes := []node{{next: make([]int, maxLevel)}}
	var upd [maxLevel]int
	for ; q > 0; q-- {
		sc.Scan()
		op := sc.Text()
		if op == "dump" {
			h := maxLevel
			for h > 0 && nodes[0].next[h-1] == 0 {
				h--
			}
			if h == 0 {
				out.WriteString("empty\n")
			}
			for lv := h - 1; lv >= 0; lv-- {
				out.WriteString("L" + strconv.Itoa(lv+1) + ":")
				for x := nodes[0].next[lv]; x != 0; x = nodes[x].next[lv] {
					out.WriteString(" " + strconv.Itoa(nodes[x].key))
				}
				out.WriteByte('\n')
			}
			continue
		}
		sc.Scan()
		k, _ := strconv.Atoi(sc.Text())
		x, steps := 0, 0
		// Levels above the height are empty, so walking them adds no moves.
		for lv := maxLevel - 1; lv >= 0; lv-- {
			for n := nodes[x].next[lv]; n != 0 && nodes[n].key < k; n = nodes[x].next[lv] {
				x = n
				steps++
			}
			upd[lv] = x
		}
		y := nodes[x].next[0]
		found := y != 0 && nodes[y].key == k
		switch {
		case op == "search" && found:
			out.WriteString("yes " + strconv.Itoa(steps) + "\n")
		case op == "search":
			out.WriteString("no " + strconv.Itoa(steps) + "\n")
		case op == "insert" && !found:
			lvl := 1
			for lvl < maxLevel && draw()>>63 == 1 {
				lvl++
			}
			y = len(nodes)
			nodes = append(nodes, node{k, make([]int, lvl)})
			for lv := range lvl {
				nodes[y].next[lv] = nodes[upd[lv]].next[lv]
				nodes[upd[lv]].next[lv] = y
			}
		case op == "delete" && found:
			for lv, n := range nodes[y].next {
				nodes[upd[lv]].next[lv] = n
			}
		}
	}
}
