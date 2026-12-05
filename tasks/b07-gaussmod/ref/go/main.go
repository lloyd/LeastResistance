package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
	"strings"
)

func power(b, e, p int64) int64 {
	r := int64(1)
	for ; e > 0; e >>= 1 {
		if e&1 == 1 {
			r = r * b % p
		}
		b = b * b % p
	}
	return r
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<20)
	sc.Split(bufio.ScanWords)
	next := func() int64 {
		sc.Scan()
		v, _ := strconv.ParseInt(sc.Text(), 10, 64)
		return v
	}
	p, n, m := next(), int(next()), int(next())
	a := make([][]int64, n)
	for i := range a {
		a[i] = make([]int64, m+1)
		for j := range a[i] {
			a[i][j] = (next()%p + p) % p
		}
	}
	var piv []int
	for c := 0; c <= m; c++ {
		r := len(piv)
		k := r
		for k < n && a[k][c] == 0 {
			k++
		}
		if k == n {
			continue
		}
		a[k], a[r] = a[r], a[k]
		inv := power(a[r][c], p-2, p)
		for j := range a[r] {
			a[r][j] = a[r][j] * inv % p
		}
		for i := range a {
			f := a[i][c]
			if i == r || f == 0 {
				continue
			}
			for j := range a[i] {
				a[i][j] = ((a[i][j]-f*a[r][j])%p + p) % p
			}
		}
		piv = append(piv, c)
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	rank := len(piv)
	if rank > 0 && piv[rank-1] == m {
		fmt.Fprintf(out, "rank %d\nnone\n", rank-1)
		return
	}
	kind := "many"
	if rank == m {
		kind = "unique"
	}
	fmt.Fprintf(out, "rank %d\n%s\n", rank, kind)
	x := make([]int64, m)
	print := func() {
		s := make([]string, m)
		for j, v := range x {
			s[j] = strconv.FormatInt(v, 10)
		}
		fmt.Fprintln(out, strings.Join(s, " "))
	}
	for i, c := range piv {
		x[c] = a[i][m]
	}
	print()
	for f, r := 0, 0; f < m; f++ {
		if r < rank && piv[r] == f {
			r++
			continue
		}
		for j := range x {
			x[j] = 0
		}
		x[f] = 1
		for i, c := range piv {
			x[c] = (p - a[i][f]) % p
		}
		print()
	}
}
