package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

type node struct {
	lo, hi, max int
	h           int
	l, r        *node
}

func height(n *node) int {
	if n == nil {
		return 0
	}
	return n.h
}

func cmp(n *node, lo, hi int) int {
	if lo != n.lo {
		return lo - n.lo
	}
	return hi - n.hi
}

func fix(n *node) {
	n.h = 1 + max(height(n.l), height(n.r))
	n.max = n.hi
	if n.l != nil {
		n.max = max(n.max, n.l.max)
	}
	if n.r != nil {
		n.max = max(n.max, n.r.max)
	}
}

func rotRight(n *node) *node {
	x := n.l
	n.l, x.r = x.r, n
	fix(n)
	fix(x)
	return x
}

func rotLeft(n *node) *node {
	x := n.r
	n.r, x.l = x.l, n
	fix(n)
	fix(x)
	return x
}

func balance(n *node) *node {
	fix(n)
	switch b := height(n.l) - height(n.r); {
	case b > 1:
		if height(n.l.l) < height(n.l.r) {
			n.l = rotLeft(n.l)
		}
		return rotRight(n)
	case b < -1:
		if height(n.r.r) < height(n.r.l) {
			n.r = rotRight(n.r)
		}
		return rotLeft(n)
	}
	return n
}

func insert(n *node, lo, hi int) *node {
	if n == nil {
		return &node{lo: lo, hi: hi, max: hi, h: 1}
	}
	if cmp(n, lo, hi) < 0 {
		n.l = insert(n.l, lo, hi)
	} else {
		n.r = insert(n.r, lo, hi)
	}
	return balance(n)
}

func remove(n *node, lo, hi int) *node {
	switch c := cmp(n, lo, hi); {
	case c < 0:
		n.l = remove(n.l, lo, hi)
	case c > 0:
		n.r = remove(n.r, lo, hi)
	case n.l == nil:
		return n.r
	case n.r == nil:
		return n.l
	default:
		s := n.r
		for s.l != nil {
			s = s.l
		}
		n.lo, n.hi = s.lo, s.hi
		n.r = remove(n.r, s.lo, s.hi)
	}
	return balance(n)
}

func contains(n *node, lo, hi int) bool {
	for n != nil && cmp(n, lo, hi) != 0 {
		if cmp(n, lo, hi) < 0 {
			n = n.l
		} else {
			n = n.r
		}
	}
	return n != nil
}

func query(n *node, a, b int, out []string) []string {
	if n == nil || n.max < a {
		return out
	}
	out = query(n.l, a, b, out)
	if n.lo > b {
		return out
	}
	if n.hi >= a {
		out = append(out, strconv.Itoa(n.lo)+","+strconv.Itoa(n.hi))
	}
	return query(n.r, a, b, out)
}

func pre(n *node, out []string) []string {
	if n == nil {
		return out
	}
	out = append(out, strconv.Itoa(n.lo)+","+strconv.Itoa(n.hi)+","+strconv.Itoa(n.max))
	return pre(n.r, pre(n.l, out))
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	sc.Scan()
	var root *node
	size := 0
	for sc.Scan() {
		f := strings.Fields(sc.Text())
		var x, y int
		if len(f) > 1 {
			x, _ = strconv.Atoi(f[1])
			y = x
		}
		if len(f) > 2 {
			y, _ = strconv.Atoi(f[2])
		}
		switch f[0] {
		case "insert":
			if contains(root, x, y) {
				w.WriteString("exists\n")
			} else {
				root, size = insert(root, x, y), size+1
				w.WriteString("added\n")
			}
		case "delete":
			if contains(root, x, y) {
				root, size = remove(root, x, y), size-1
				w.WriteString("deleted\n")
			} else {
				w.WriteString("missing\n")
			}
		case "stab", "overlap":
			res := query(root, x, y, nil)
			if len(res) == 0 {
				res = []string{"none"}
			}
			w.WriteString(strings.Join(res, " ") + "\n")
		case "size":
			w.WriteString(strconv.Itoa(size) + "\n")
		default:
			w.WriteString(strings.Join(pre(root, []string{"tree:"}), " ") + "\n")
		}
	}
}
