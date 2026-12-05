package main

import (
	"bufio"
	"cmp"
	"io"
	"os"
	"slices"
	"strconv"
	"strings"
	"unicode/utf8"
)

type key struct {
	col  int
	typ  byte
	sign int
}

// One key's value for one record; which field is used depends on the key type.
type val struct {
	s string
	i int64
	f float64
}

type rec struct {
	line string
	vals []val
}

func asciiLower(s string) string {
	b := []byte(s)
	for i, c := range b {
		if c >= 'A' && c <= 'Z' {
			b[i] = c + 32
		}
	}
	return string(b)
}

func convert(typ byte, f string) val {
	switch typ {
	case 's':
		return val{s: f}
	case 'i':
		return val{s: asciiLower(f)}
	case 'n':
		n, _ := strconv.ParseInt(f, 10, 64)
		return val{i: n}
	case 'f':
		// On overflow ParseFloat reports ErrRange but returns the signed infinity, which is wanted.
		x, _ := strconv.ParseFloat(f, 64)
		return val{f: x}
	}
	return val{i: int64(utf8.RuneCountInString(f))}
}

func compare(typ byte, a, b val) int {
	switch typ {
	case 's', 'i':
		return strings.Compare(a.s, b.s)
	case 'f':
		return cmp.Compare(a.f, b.f)
	}
	return cmp.Compare(a.i, b.i)
}

func main() {
	data, err := io.ReadAll(os.Stdin)
	if err != nil {
		return
	}
	lines := strings.Split(string(data), "\n")
	n, _ := strconv.Atoi(lines[0])
	var keys []key
	for _, k := range strings.Split(lines[1], ",") {
		sign := 1
		if strings.HasSuffix(k, "-") {
			sign, k = -1, k[:len(k)-1]
		}
		col, _ := strconv.Atoi(k[:len(k)-1])
		keys = append(keys, key{col - 1, k[len(k)-1], sign})
	}
	recs := make([]rec, n)
	for i, line := range lines[2 : 2+n] {
		fields := strings.Split(line, "|")
		r := rec{line: line}
		for _, k := range keys {
			r.vals = append(r.vals, convert(k.typ, fields[k.col]))
		}
		recs[i] = r
	}
	// sort.Slice and slices.SortFunc are not stable.
	slices.SortStableFunc(recs, func(a, b rec) int {
		for j, k := range keys {
			if c := compare(k.typ, a.vals[j], b.vals[j]); c != 0 {
				return k.sign * c
			}
		}
		return 0
	})
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, r := range recs {
		out.WriteString(r.line)
		out.WriteByte('\n')
	}
}
