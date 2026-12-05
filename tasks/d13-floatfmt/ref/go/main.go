package main

import (
	"bufio"
	"fmt"
	"io"
	"math"
	"os"
	"strconv"
	"strings"
)

func infText(x float64) string {
	if x < 0 {
		return "-inf"
	}
	return "inf"
}

func short(x float64) string {
	if math.IsInf(x, 0) {
		return infText(x)
	}
	sign := ""
	if math.Signbit(x) {
		sign = "-"
	}
	if x == 0 {
		return sign + "0"
	}
	mant, exp, _ := strings.Cut(strconv.FormatFloat(math.Abs(x), 'e', -1, 64), "e")
	d := strings.Replace(mant, ".", "", 1)
	p, _ := strconv.Atoi(exp)
	n := len(d)
	switch {
	case p < -5 || p > 14:
		rest := ""
		if n > 1 {
			rest = "." + d[1:]
		}
		ps := "+"
		if p < 0 {
			ps, p = "-", -p
		}
		return fmt.Sprintf("%s%s%se%s%d", sign, d[:1], rest, ps, p)
	case p >= n-1:
		return sign + d + strings.Repeat("0", p-n+1)
	case p >= 0:
		return sign + d[:p+1] + "." + d[p+1:]
	default:
		return sign + "0." + strings.Repeat("0", -p-1) + d
	}
}

// ParseFloat reports ErrRange for overflow but still returns the correctly signed infinity.
func parse(s string) float64 {
	x, _ := strconv.ParseFloat(s, 64)
	return x
}

func run(line string) string {
	a := strings.Split(line, " ")
	x := parse(a[1])
	switch a[0] {
	case "short":
		return short(x)
	case "fix", "sci":
		if math.IsInf(x, 0) {
			return infText(x)
		}
		k, _ := strconv.Atoi(a[2])
		format := byte('f')
		if a[0] == "sci" {
			format = 'e'
		}
		return strconv.FormatFloat(x, format, k, 64)
	case "bits":
		return fmt.Sprintf("%016x", math.Float64bits(x))
	case "next":
		return short(math.Nextafter(x, math.Inf(1)))
	case "add":
		return short(x + parse(a[2]))
	}
	return short(x * parse(a[2]))
}

func main() {
	data, err := io.ReadAll(os.Stdin)
	if err != nil {
		return
	}
	lines := strings.Split(string(data), "\n")
	n, _ := strconv.Atoi(lines[0])
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, line := range lines[1 : 1+n] {
		fmt.Fprintln(out, run(line))
	}
}
