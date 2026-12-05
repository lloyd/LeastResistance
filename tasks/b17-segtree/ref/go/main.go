package main

import (
	"bufio"
	"math"
	"os"
	"strconv"
	"strings"
)

type segTree struct {
	sum, mn, tag []int
	isSet        []bool
}

func (t *segTree) pull(k int) {
	t.sum[k] = t.sum[2*k] + t.sum[2*k+1]
	t.mn[k] = min(t.mn[2*k], t.mn[2*k+1])
}

func (t *segTree) build(k, lo, hi int, a []int) {
	if lo == hi {
		t.sum[k], t.mn[k] = a[lo], a[lo]
		return
	}
	mid := (lo + hi) / 2
	t.build(2*k, lo, mid, a)
	t.build(2*k+1, mid+1, hi, a)
	t.pull(k)
}

func (t *segTree) apply(k, length int, set bool, v int) {
	if set {
		t.sum[k], t.mn[k], t.tag[k], t.isSet[k] = v*length, v, v, true
	} else {
		t.sum[k] += v * length
		t.mn[k] += v
		t.tag[k] += v
	}
}

func (t *segTree) push(k, lo, mid, hi int) {
	if t.isSet[k] || t.tag[k] != 0 {
		t.apply(2*k, mid-lo+1, t.isSet[k], t.tag[k])
		t.apply(2*k+1, hi-mid, t.isSet[k], t.tag[k])
		t.isSet[k], t.tag[k] = false, 0
	}
}

func (t *segTree) update(k, lo, hi, l, r int, set bool, v int) {
	if r < lo || hi < l {
		return
	}
	if l <= lo && hi <= r {
		t.apply(k, hi-lo+1, set, v)
		return
	}
	mid := (lo + hi) / 2
	t.push(k, lo, mid, hi)
	t.update(2*k, lo, mid, l, r, set, v)
	t.update(2*k+1, mid+1, hi, l, r, set, v)
	t.pull(k)
}

func (t *segTree) query(k, lo, hi, l, r int) (int, int) {
	if r < lo || hi < l {
		return 0, math.MaxInt64
	}
	if l <= lo && hi <= r {
		return t.sum[k], t.mn[k]
	}
	mid := (lo + hi) / 2
	t.push(k, lo, mid, hi)
	s1, m1 := t.query(2*k, lo, mid, l, r)
	s2, m2 := t.query(2*k+1, mid+1, hi, l, r)
	return s1 + s2, min(m1, m2)
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<24)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	sc.Scan()
	n, _ := strconv.Atoi(strings.Fields(sc.Text())[0])
	sc.Scan()
	a := make([]int, n)
	for i, f := range strings.Fields(sc.Text()) {
		a[i], _ = strconv.Atoi(f)
	}
	t := &segTree{make([]int, 4*n), make([]int, 4*n), make([]int, 4*n), make([]bool, 4*n)}
	t.build(1, 0, n-1, a)
	for sc.Scan() {
		f := strings.Fields(sc.Text())
		l, _ := strconv.Atoi(f[1])
		r, _ := strconv.Atoi(f[2])
		switch f[0] {
		case "add", "set":
			v, _ := strconv.Atoi(f[3])
			t.update(1, 0, n-1, l, r, f[0] == "set", v)
		case "sum":
			s, _ := t.query(1, 0, n-1, l, r)
			w.WriteString(strconv.Itoa(s) + "\n")
		default:
			_, m := t.query(1, 0, n-1, l, r)
			w.WriteString(strconv.Itoa(m) + "\n")
		}
	}
}
