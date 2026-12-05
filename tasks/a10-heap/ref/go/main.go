package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Split(bufio.ScanWords)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	var a []int
	for ; q > 0; q-- {
		sc.Scan()
		switch op := sc.Text(); {
		case op == "push":
			sc.Scan()
			x, _ := strconv.Atoi(sc.Text())
			a = append(a, x)
			for i := len(a) - 1; i > 0 && a[(i-1)/2] > a[i]; i = (i - 1) / 2 {
				a[(i-1)/2], a[i] = a[i], a[(i-1)/2]
			}
		case (op == "pop" || op == "peek") && len(a) == 0:
			fmt.Fprintln(out, "empty")
		case op == "peek":
			fmt.Fprintln(out, a[0])
		case op == "pop":
			fmt.Fprintln(out, a[0])
			a[0] = a[len(a)-1]
			a = a[:len(a)-1]
			for i := 0; 2*i+1 < len(a); {
				c := 2*i + 1
				if c+1 < len(a) && a[c+1] < a[c] {
					c++
				}
				if a[c] >= a[i] {
					break
				}
				a[c], a[i] = a[i], a[c]
				i = c
			}
		case op == "size":
			fmt.Fprintln(out, len(a))
		default:
			out.WriteString("heap:")
			for _, x := range a {
				out.WriteString(" " + strconv.Itoa(x))
			}
			out.WriteByte('\n')
		}
	}
}
