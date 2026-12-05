package main

import (
	"bufio"
	"math"
	"os"
	"strconv"
	"strings"
)

const golden = 0x9E3779B97F4A7C15

func mix64(z uint64) uint64 {
	z += golden
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ^ (z >> 27)) * 0x94D049BB133111EB
	return z ^ (z >> 31)
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	head := strings.Fields(sc.Text())
	d, _ := strconv.Atoi(head[0])
	w, _ := strconv.ParseUint(head[1], 10, 64)
	seed, _ := strconv.ParseUint(head[2], 10, 64)
	plain := head[3] == "plain"
	q, _ := strconv.Atoi(head[4])
	seeds := make([]uint64, d)
	rows := make([][]int64, d)
	for j := range seeds {
		seeds[j] = mix64(seed + uint64(j)*golden)
		rows[j] = make([]int64, w)
	}
	cell := make([]*int64, d)
	for ; q > 0 && sc.Scan(); q-- {
		f := strings.Fields(sc.Text())
		if f[0] == "dump" {
			for _, r := range rows {
				for c, v := range r {
					if c > 0 {
						out.WriteByte(' ')
					}
					out.WriteString(strconv.FormatInt(v, 10))
				}
				out.WriteByte('\n')
			}
			continue
		}
		x, _ := strconv.ParseUint(f[1], 10, 64)
		est := int64(math.MaxInt64)
		for j, s := range seeds {
			cell[j] = &rows[j][mix64(x^s)%w]
			est = min(est, *cell[j])
		}
		if f[0] == "est" {
			out.WriteString(strconv.FormatInt(est, 10) + "\n")
			continue
		}
		c, _ := strconv.ParseInt(f[2], 10, 64)
		for _, p := range cell {
			if plain {
				*p += c
			} else {
				*p = max(*p, est+c)
			}
		}
	}
}
