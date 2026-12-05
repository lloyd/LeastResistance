package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
	"strings"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Split(bufio.ScanWords)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	for ; q > 0; q-- {
		sc.Scan()
		op := sc.Text()
		sc.Scan()
		s := sc.Text()
		var b strings.Builder
		for i := 0; i < len(s); {
			j := i
			if op == "E" {
				for j < len(s) && s[j] == s[i] {
					j++
				}
				fmt.Fprintf(&b, "%d%c", j-i, s[i])
			} else {
				for s[j] >= '0' && s[j] <= '9' {
					j++
				}
				n, _ := strconv.Atoi(s[i:j])
				b.WriteString(strings.Repeat(s[j:j+1], n))
				j++
			}
			i = j
		}
		fmt.Fprintln(out, b.String())
	}
}
