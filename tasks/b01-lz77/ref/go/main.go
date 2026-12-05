package main

import (
	"bufio"
	"fmt"
	"os"
)

func main() {
	in := bufio.NewReaderSize(os.Stdin, 1<<20)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	var mode string
	fmt.Fscan(in, &mode)
	if mode == "compress" {
		var w, mx int
		var s string
		fmt.Fscan(in, &w, &mx, &s)
		n := len(s)
		var tokens []string
		for i := 0; i < n; {
			limit := min(mx, n-1-i)
			best, off := 0, 0
			for j := i - 1; j >= max(0, i-w) && best < limit; j-- {
				l := 0
				for l < limit && s[j+l] == s[i+l] {
					l++
				}
				if l > best {
					best, off = l, i-j
				}
			}
			tokens = append(tokens, fmt.Sprintf("%d %d %c", off, best, s[i+best]))
			i += best + 1
		}
		fmt.Fprintln(out, len(tokens))
		for _, t := range tokens {
			fmt.Fprintln(out, t)
		}
	} else {
		var k int
		fmt.Fscan(in, &k)
		var text []byte
		for ; k > 0; k-- {
			var off, length int
			var c string
			fmt.Fscan(in, &off, &length, &c)
			for ; length > 0; length-- {
				text = append(text, text[len(text)-off])
			}
			text = append(text, c[0])
		}
		out.Write(text)
		out.WriteByte('\n')
	}
}
