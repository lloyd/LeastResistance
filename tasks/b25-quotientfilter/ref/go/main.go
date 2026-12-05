package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

type filter struct {
	count          int
	occ, cont, shf []bool
	rem            []uint64
}

var n int

func next(i int) int { return (i + 1) & (n - 1) }

func newFilter() *filter {
	return &filter{occ: make([]bool, n), cont: make([]bool, n), shf: make([]bool, n), rem: make([]uint64, n)}
}

func (f *filter) used(i int) bool { return f.occ[i] || f.cont[i] || f.shf[i] }

func (f *filter) runStart(x int) int {
	b := x
	for f.shf[b] {
		b = (b - 1) & (n - 1)
	}
	s := b
	for b != x {
		for s = next(s); f.cont[s]; s = next(s) {
		}
		for b = next(b); !f.occ[b]; b = next(b) {
		}
	}
	return s
}

func (f *filter) lookup(x int, v uint64) bool {
	if !f.occ[x] {
		return false
	}
	p := f.runStart(x)
	for {
		if f.rem[p] == v {
			return true
		}
		if p = next(p); !f.cont[p] {
			return false
		}
	}
}

func (f *filter) insert(x int, v uint64) bool {
	if !f.used(x) {
		f.occ[x], f.rem[x] = true, v
		f.count++
		return true
	}
	had := f.occ[x]
	f.occ[x] = true
	s := f.runStart(x)
	p := s
	if had {
		for f.rem[p] < v && f.cont[next(p)] {
			p = next(p)
		}
		if f.rem[p] == v {
			return false
		}
		if f.rem[p] < v {
			p = next(p)
		}
	}
	rem, cont, shf := v, had && p != s, p != x
	for i := p; ; i = next(i) {
		empty := !f.used(i)
		rem, f.rem[i], cont, f.cont[i], f.shf[i] = f.rem[i], rem, f.cont[i], cont, shf
		shf = true
		if empty {
			break
		}
	}
	if had && p == s {
		f.cont[next(s)] = true
	}
	f.count++
	return true
}

func (f *filter) fingerprints() (xs []int, vs []uint64) {
	for x := 0; x < n; x++ {
		if !f.occ[x] {
			continue
		}
		p := f.runStart(x)
		for {
			xs, vs = append(xs, x), append(vs, f.rem[p])
			if p = next(p); !f.cont[p] {
				break
			}
		}
	}
	return xs, vs
}

func bit(b bool) string {
	if b {
		return "1"
	}
	return "0"
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	head := strings.Fields(sc.Text())
	qbits, _ := strconv.Atoi(head[0])
	rbits, _ := strconv.Atoi(head[1])
	ops, _ := strconv.Atoi(head[2])
	n = 1 << qbits
	filters := map[string]*filter{"A": newFilter(), "B": newFilter()}
	for ; ops > 0 && sc.Scan(); ops-- {
		w := strings.Fields(sc.Text())
		f := filters[w[1]]
		switch w[0] {
		case "count":
			out.WriteString(strconv.Itoa(f.count) + "\n")
		case "dump":
			out.WriteString(w[1] + ":")
			for i := 0; i < n; i++ {
				if f.used(i) {
					out.WriteString(" " + bit(f.occ[i]) + bit(f.cont[i]) + bit(f.shf[i]) + ":" + strconv.FormatUint(f.rem[i], 10))
				} else {
					out.WriteString(" .")
				}
			}
			out.WriteByte('\n')
		case "merge":
			added := 0
			xs, vs := filters[w[2]].fingerprints()
			for i, x := range xs {
				if f.insert(x, vs[i]) {
					added++
				}
			}
			out.WriteString(strconv.Itoa(added) + "\n")
		default:
			z, _ := strconv.ParseUint(w[2], 10, 64)
			z += 0x9E3779B97F4A7C15
			z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
			z = (z ^ (z >> 27)) * 0x94D049BB133111EB
			fp := (z ^ (z >> 31)) >> (64 - qbits - rbits)
			x, v := int(fp>>rbits), fp&(1<<rbits-1)
			switch {
			case w[0] == "insert" && f.insert(x, v):
				out.WriteString("ok\n")
			case w[0] == "insert":
				out.WriteString("dup\n")
			case f.lookup(x, v):
				out.WriteString("yes\n")
			default:
				out.WriteString("no\n")
			}
		}
	}
}
