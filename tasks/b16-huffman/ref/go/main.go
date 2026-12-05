package main

import (
	"bufio"
	"fmt"
	"os"
	"slices"
	"strconv"
	"strings"
)

func main() {
	in := bufio.NewReaderSize(os.Stdin, 1<<20)
	readLine := func() string {
		s, _ := in.ReadString('\n')
		return strings.TrimSuffix(s, "\n")
	}
	mode := readLine()
	var sym []int
	var weight []int
	var text string
	if mode == "encode" {
		text = readLine()
		var count [128]int
		for i := range len(text) {
			count[text[i]]++
		}
		for b, f := range count {
			if f > 0 {
				sym, weight = append(sym, b), append(weight, f)
			}
		}
	} else {
		m, _ := strconv.Atoi(readLine())
		sym, weight = make([]int, m), make([]int, m)
		for i := range m {
			fmt.Sscan(readLine(), &sym[i], &weight[i])
		}
	}
	m := len(sym)
	var kids [][2]int
	live := make([]int, m)
	for i := range live {
		live[i] = i
	}
	// live stays in id order, so the first minimum found has the smallest id.
	takeMin := func() int {
		best := 0
		for i, id := range live {
			if weight[id] < weight[live[best]] {
				best = i
			}
		}
		id := live[best]
		live = slices.Delete(live, best, best+1)
		return id
	}
	for len(live) > 1 {
		x := takeMin()
		y := takeMin()
		kids = append(kids, [2]int{x, y})
		weight = append(weight, weight[x]+weight[y])
		live = append(live, len(weight)-1)
	}
	root := len(weight) - 1
	code := make([]string, len(weight))
	if m == 1 {
		code[0] = "0"
	}
	for node := root; node >= m; node-- {
		code[kids[node-m][0]] = code[node] + "0"
		code[kids[node-m][1]] = code[node] + "1"
	}

	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	if mode == "encode" {
		var index [128]int
		fmt.Fprintln(out, m)
		for i, b := range sym {
			fmt.Fprintln(out, b, weight[i], code[i])
			index[b] = i
		}
		var bits strings.Builder
		for i := range len(text) {
			bits.WriteString(code[index[text[i]]])
		}
		s := bits.String()
		fmt.Fprintln(out, len(s))
		s += strings.Repeat("0", (8-len(s)%8)%8)
		for i := 0; i < len(s); i += 8 {
			v, _ := strconv.ParseUint(s[i:i+8], 2, 8)
			fmt.Fprintf(out, "%02x", v)
		}
		out.WriteByte('\n')
	} else {
		nbits, _ := strconv.Atoi(readLine())
		hex := readLine()
		node := root
		for i := range nbits {
			v, _ := strconv.ParseUint(hex[i/4:i/4+1], 16, 8)
			if m > 1 {
				node = kids[node-m][v>>(3-i%4)&1]
			}
			if node < m {
				out.WriteByte(byte(sym[node]))
				node = root
			}
		}
		out.WriteByte('\n')
	}
}
