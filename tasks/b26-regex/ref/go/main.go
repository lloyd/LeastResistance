package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
	"strings"
)

const all = 1<<26 - 1

type nfa struct {
	pat           string
	pos           int
	mask          []uint32
	out           []int
	eps           [][]int
	start, accept int
}

func (n *nfa) node(m uint32, o int) int {
	n.mask = append(n.mask, m)
	n.out = append(n.out, o)
	n.eps = append(n.eps, nil)
	return len(n.mask) - 1
}

func (n *nfa) peek() byte {
	if n.pos < len(n.pat) {
		return n.pat[n.pos]
	}
	return 0
}

func (n *nfa) alt() (int, int) {
	s, e := n.seq()
	for n.peek() == '|' {
		n.pos++
		gs, ge := n.seq()
		s2, e2 := n.node(0, -1), n.node(0, -1)
		n.eps[s2] = append(n.eps[s2], s, gs)
		n.eps[e] = append(n.eps[e], e2)
		n.eps[ge] = append(n.eps[ge], e2)
		s, e = s2, e2
	}
	return s, e
}

func (n *nfa) seq() (int, int) {
	s := n.node(0, -1)
	e := s
	for c := n.peek(); c != 0 && c != '|' && c != ')'; c = n.peek() {
		gs, ge := n.piece()
		n.eps[e] = append(n.eps[e], gs)
		e = ge
	}
	return s, e
}

func (n *nfa) piece() (int, int) {
	s, e := n.atom()
	switch n.peek() {
	case '*':
		n.pos++
		s2, e2 := n.node(0, -1), n.node(0, -1)
		n.eps[s2] = append(n.eps[s2], s, e2)
		n.eps[e] = append(n.eps[e], s, e2)
		return s2, e2
	case '+':
		n.pos++
		e2 := n.node(0, -1)
		n.eps[e] = append(n.eps[e], s, e2)
		return s, e2
	case '?':
		n.pos++
		s2 := n.node(0, -1)
		n.eps[s2] = append(n.eps[s2], s, e)
		return s2, e
	}
	return s, e
}

func (n *nfa) atom() (int, int) {
	c := n.pat[n.pos]
	n.pos++
	var m uint32
	switch c {
	case '(':
		s, e := n.alt()
		n.pos++
		return s, e
	case '.':
		m = all
	case '[':
		neg := n.peek() == '^'
		if neg {
			n.pos++
		}
		for n.pat[n.pos] != ']' {
			lo, hi := n.pat[n.pos], n.pat[n.pos]
			if n.pat[n.pos+1] == '-' {
				hi = n.pat[n.pos+2]
				n.pos += 2
			}
			n.pos++
			for k := lo; k <= hi; k++ {
				m |= 1 << (k - 'a')
			}
		}
		n.pos++
		if neg {
			m = all &^ m
		}
	default:
		m = 1 << (c - 'a')
	}
	e := n.node(0, -1)
	return n.node(m, e), e
}

func (n *nfa) closure(states []int, seen []int, stamp int) ([]int, bool) {
	var list []int
	stack := []int{}
	for _, t := range states {
		if seen[t] != stamp {
			seen[t] = stamp
			stack = append(stack, t)
		}
	}
	for len(stack) > 0 {
		u := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		list = append(list, u)
		for _, t := range n.eps[u] {
			if seen[t] != stamp {
				seen[t] = stamp
				stack = append(stack, t)
			}
		}
	}
	return list, seen[n.accept] == stamp
}

func (n *nfa) search(s string) string {
	seen := make([]int, len(n.mask))
	stamp := 0
	for i := 0; i <= len(s); i++ {
		stamp++
		cur, acc := n.closure([]int{n.start}, seen, stamp)
		best := -1
		if acc {
			best = i
		}
		for j := i; j < len(s) && len(cur) > 0; j++ {
			bit := uint32(1) << (s[j] - 'a')
			var next []int
			for _, t := range cur {
				if n.mask[t]&bit != 0 {
					next = append(next, n.out[t])
				}
			}
			stamp++
			if cur, acc = n.closure(next, seen, stamp); acc {
				best = j + 1
			}
		}
		if best >= 0 {
			return fmt.Sprintf("%d %d", i, best)
		}
	}
	return "none"
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	var res []string
	for ; q > 0; q-- {
		sc.Scan()
		n := &nfa{pat: sc.Text()}
		n.start, n.accept = n.alt()
		sc.Scan()
		res = append(res, n.search(sc.Text()))
	}
	fmt.Println(strings.Join(res, "\n"))
}
