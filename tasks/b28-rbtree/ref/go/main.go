package main

import (
	"bufio"
	"os"
	"strconv"
)

// Node 0 is the black nil sentinel; deletion fixup reads and writes its parent.
var (
	key  = []int{0}
	ch   = [][2]int{{0, 0}}
	par  = []int{0}
	sz   = []int{0}
	red  = []bool{false}
	root = 0
)

func b2i(b bool) int {
	if b {
		return 1
	}
	return 0
}

func rotate(x, d int) {
	y := ch[x][1-d]
	m, p := ch[y][d], par[x]
	ch[x][1-d] = m
	if m != 0 {
		par[m] = x
	}
	par[y] = p
	if p == 0 {
		root = y
	} else {
		ch[p][b2i(ch[p][1] == x)] = y
	}
	ch[y][d] = x
	par[x] = y
	sz[y] = sz[x]
	sz[x] = sz[ch[x][0]] + sz[ch[x][1]] + 1
}

func find(k int) int {
	x := root
	for x != 0 && key[x] != k {
		x = ch[x][b2i(k > key[x])]
	}
	return x
}

func transplant(u, v int) {
	p := par[u]
	if p == 0 {
		root = v
	} else {
		ch[p][b2i(ch[p][1] == u)] = v
	}
	par[v] = p
}

func insert(k int) {
	if find(k) != 0 {
		return
	}
	z, p := len(key), 0
	for x := root; x != 0; x = ch[x][b2i(k > key[x])] {
		sz[x]++
		p = x
	}
	key = append(key, k)
	ch = append(ch, [2]int{})
	par = append(par, p)
	sz = append(sz, 1)
	red = append(red, true)
	if p == 0 {
		root = z
	} else {
		ch[p][b2i(k > key[p])] = z
	}
	for red[par[z]] {
		q := par[z]
		g := par[q]
		d := b2i(ch[g][1] == q)
		if y := ch[g][1-d]; red[y] {
			red[q], red[y], red[g] = false, false, true
			z = g
		} else {
			if z == ch[q][1-d] {
				z = q
				rotate(z, d)
			}
			red[par[z]] = false
			red[par[par[z]]] = true
			rotate(par[par[z]], 1-d)
		}
	}
	red[root] = false
}

func remove(k int) {
	z := find(k)
	if z == 0 {
		return
	}
	y, x := z, 0
	if ch[z][0] != 0 && ch[z][1] != 0 {
		for y = ch[z][1]; ch[y][0] != 0; {
			y = ch[y][0]
		}
	}
	for a := par[y]; a != 0; a = par[a] {
		sz[a]--
	}
	black := !red[y]
	if ch[z][0] == 0 || ch[z][1] == 0 {
		x = ch[z][b2i(ch[z][0] == 0)]
		transplant(z, x)
	} else {
		x = ch[y][1]
		if par[y] == z {
			par[x] = y
		} else {
			transplant(y, x)
			ch[y][1] = ch[z][1]
			par[ch[y][1]] = y
		}
		transplant(z, y)
		ch[y][0] = ch[z][0]
		par[ch[y][0]] = y
		red[y] = red[z]
		sz[y] = sz[z]
	}
	if !black {
		return
	}
	for x != root && !red[x] {
		p := par[x]
		d := b2i(ch[p][0] != x)
		w := ch[p][1-d]
		if red[w] {
			red[w], red[p] = false, true
			rotate(p, d)
			w = ch[p][1-d]
		}
		if !red[ch[w][0]] && !red[ch[w][1]] {
			red[w] = true
			x = p
		} else {
			if !red[ch[w][1-d]] {
				red[ch[w][d]], red[w] = false, true
				rotate(w, 1-d)
				w = ch[p][1-d]
			}
			red[w], red[p] = red[p], false
			red[ch[w][1-d]] = false
			rotate(p, d)
			x = root
		}
	}
	red[x] = false
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Split(bufio.ScanWords)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	for ; q > 0; q-- {
		sc.Scan()
		op, v := sc.Text(), 0
		if op != "dump" {
			sc.Scan()
			v, _ = strconv.Atoi(sc.Text())
		}
		switch op {
		case "insert":
			insert(v)
		case "delete":
			remove(v)
		case "rank":
			r := 0
			for x := root; x != 0; {
				if key[x] < v {
					r += sz[ch[x][0]] + 1
					x = ch[x][1]
				} else {
					x = ch[x][0]
				}
			}
			out.WriteString(strconv.Itoa(r) + "\n")
		case "select":
			if v > sz[root] {
				out.WriteString("none\n")
				continue
			}
			x := root
			for v != sz[ch[x][0]]+1 {
				if v <= sz[ch[x][0]] {
					x = ch[x][0]
				} else {
					v -= sz[ch[x][0]] + 1
					x = ch[x][1]
				}
			}
			out.WriteString(strconv.Itoa(key[x]) + "\n")
		default:
			out.WriteString("tree:")
			var st []int
			if root != 0 {
				st = append(st, root)
			}
			for len(st) > 0 {
				x := st[len(st)-1]
				st = st[:len(st)-1]
				c := "B"
				if red[x] {
					c = "R"
				}
				out.WriteString(" " + strconv.Itoa(key[x]) + c)
				if ch[x][1] != 0 {
					st = append(st, ch[x][1])
				}
				if ch[x][0] != 0 {
					st = append(st, ch[x][0])
				}
			}
			out.WriteByte('\n')
		}
	}
}
