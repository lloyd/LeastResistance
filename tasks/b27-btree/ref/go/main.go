package main

import (
	"bufio"
	"os"
	"slices"
	"strconv"
)

type node struct {
	keys []int
	kids []*node
}

var (
	t    int
	root = &node{}
)

func (x *node) below(k int) int {
	i, _ := slices.BinarySearch(x.keys, k)
	return i
}

func find(k int) bool {
	for x := root; ; {
		i := x.below(k)
		if i < len(x.keys) && x.keys[i] == k {
			return true
		}
		if len(x.kids) == 0 {
			return false
		}
		x = x.kids[i]
	}
}

func split(x *node, j int) {
	c := x.kids[j]
	r := &node{keys: slices.Clone(c.keys[t:])}
	if len(c.kids) > 0 {
		r.kids = slices.Clone(c.kids[t:])
		c.kids = c.kids[:t]
	}
	x.keys = slices.Insert(x.keys, j, c.keys[t-1])
	x.kids = slices.Insert(x.kids, j+1, r)
	c.keys = c.keys[:t-1]
}

func insert(k int) {
	if len(root.keys) == 2*t-1 {
		root = &node{kids: []*node{root}}
		split(root, 0)
	}
	x := root
	for len(x.kids) > 0 {
		j := x.below(k)
		if len(x.kids[j].keys) == 2*t-1 {
			split(x, j)
			if k > x.keys[j] {
				j++
			}
		}
		x = x.kids[j]
	}
	x.keys = slices.Insert(x.keys, x.below(k), k)
}

func merge(x *node, j int) *node {
	a, b := x.kids[j], x.kids[j+1]
	a.keys = append(append(a.keys, x.keys[j]), b.keys...)
	a.kids = append(a.kids, b.kids...)
	x.keys = slices.Delete(x.keys, j, j+1)
	x.kids = slices.Delete(x.kids, j+1, j+2)
	return a
}

func remove(k int) {
	x := root
	for {
		j := x.below(k)
		if j < len(x.keys) && x.keys[j] == k {
			if len(x.kids) == 0 {
				x.keys = slices.Delete(x.keys, j, j+1)
				break
			}
			y, z := x.kids[j], x.kids[j+1]
			switch {
			case len(y.keys) >= t:
				w := y
				for len(w.kids) > 0 {
					w = w.kids[len(w.kids)-1]
				}
				k = w.keys[len(w.keys)-1]
				x.keys[j] = k
				x = y
			case len(z.keys) >= t:
				w := z
				for len(w.kids) > 0 {
					w = w.kids[0]
				}
				k = w.keys[0]
				x.keys[j] = k
				x = z
			default:
				x = merge(x, j)
			}
			continue
		}
		c := x.kids[j]
		if len(c.keys) == t-1 {
			hasRight := j < len(x.keys)
			switch {
			case j > 0 && len(x.kids[j-1].keys) >= t:
				l := x.kids[j-1]
				c.keys = slices.Insert(c.keys, 0, x.keys[j-1])
				x.keys[j-1] = l.keys[len(l.keys)-1]
				l.keys = l.keys[:len(l.keys)-1]
				if len(l.kids) > 0 {
					c.kids = slices.Insert(c.kids, 0, l.kids[len(l.kids)-1])
					l.kids = l.kids[:len(l.kids)-1]
				}
			case hasRight && len(x.kids[j+1].keys) >= t:
				r := x.kids[j+1]
				c.keys = append(c.keys, x.keys[j])
				x.keys[j] = r.keys[0]
				r.keys = slices.Delete(r.keys, 0, 1)
				if len(r.kids) > 0 {
					c.kids = append(c.kids, r.kids[0])
					r.kids = slices.Delete(r.kids, 0, 1)
				}
			case hasRight:
				c = merge(x, j)
			default:
				c = merge(x, j-1)
			}
		}
		x = c
	}
	if len(root.keys) == 0 && len(root.kids) > 0 {
		root = root.kids[0]
	}
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Split(bufio.ScanWords)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	t, _ = strconv.Atoi(sc.Text())
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	for ; q > 0; q-- {
		sc.Scan()
		op := sc.Text()
		if op == "dump" {
			st := []*node{root}
			for first := true; len(st) > 0; first = false {
				x := st[len(st)-1]
				st = st[:len(st)-1]
				if !first {
					out.WriteByte(' ')
				}
				out.WriteByte('[')
				for i, k := range x.keys {
					if i > 0 {
						out.WriteByte(' ')
					}
					out.WriteString(strconv.Itoa(k))
				}
				out.WriteByte(']')
				for i := len(x.kids) - 1; i >= 0; i-- {
					st = append(st, x.kids[i])
				}
			}
			out.WriteByte('\n')
			continue
		}
		sc.Scan()
		k, _ := strconv.Atoi(sc.Text())
		switch {
		case op == "find" && find(k):
			out.WriteString("yes\n")
		case op == "find":
			out.WriteString("no\n")
		case op == "insert" && !find(k):
			insert(k)
		case op == "delete" && find(k):
			remove(k)
		}
	}
}
