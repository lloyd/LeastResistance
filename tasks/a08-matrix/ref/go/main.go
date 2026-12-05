package main

import (
	"bufio"
	"os"
	"strconv"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<26)
	sc.Split(bufio.ScanWords)
	next := func() int {
		sc.Scan()
		v, _ := strconv.Atoi(sc.Text())
		return v
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	r, c, k := next(), next(), next()
	m := make([][]int, r)
	for i := range m {
		m[i] = make([]int, c)
		for j := range m[i] {
			m[i][j] = next()
		}
	}
	for t := 0; t < k%4; t++ {
		rot := make([][]int, len(m[0]))
		for j := range rot {
			rot[j] = make([]int, len(m))
			for i := range m {
				rot[j][len(m)-1-i] = m[i][j]
			}
		}
		m = rot
	}
	var s []int
	for _, row := range m {
		for j, x := range row {
			if j > 0 {
				out.WriteByte(' ')
			}
			out.WriteString(strconv.Itoa(x))
		}
		out.WriteByte('\n')
	}
	top, bot, lef, rig := 0, len(m)-1, 0, len(m[0])-1
	for top <= bot && lef <= rig {
		for j := lef; j <= rig; j++ {
			s = append(s, m[top][j])
		}
		for i := top + 1; i <= bot; i++ {
			s = append(s, m[i][rig])
		}
		for j := rig - 1; top < bot && j >= lef; j-- {
			s = append(s, m[bot][j])
		}
		for i := bot - 1; lef < rig && i > top; i-- {
			s = append(s, m[i][lef])
		}
		top, bot, lef, rig = top+1, bot-1, lef+1, rig-1
	}
	for i, x := range s {
		if i > 0 {
			out.WriteByte(' ')
		}
		out.WriteString(strconv.Itoa(x))
	}
	out.WriteByte('\n')
}
