package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

const (
	empty = iota
	tombstone
	live
)

type slot struct {
	state    int
	key, val int64
}

func mix64(z uint64) uint64 {
	z += 0x9E3779B97F4A7C15
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ^ (z >> 27)) * 0x94D049BB133111EB
	return z ^ (z >> 31)
}

func home(k int64, m int) int { return int(mix64(uint64(k)) & uint64(m-1)) }

func place(t []slot, k, v int64) {
	i := home(k, len(t))
	for j := 1; t[i].state != empty; j++ {
		i = (i + j) & (len(t) - 1)
	}
	t[i] = slot{live, k, v}
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())
	t := make([]slot, 8)
	nlive, ntomb := 0, 0
	for ; q > 0 && sc.Scan(); q-- {
		f := strings.Fields(sc.Text())
		if f[0] == "dump" {
			out.WriteString("size " + strconv.Itoa(len(t)) + " live " + strconv.Itoa(nlive) + " tomb " + strconv.Itoa(ntomb) + ":")
			for _, s := range t {
				switch s.state {
				case empty:
					out.WriteString(" .")
				case tombstone:
					out.WriteString(" #")
				default:
					out.WriteString(" " + strconv.FormatInt(s.key, 10) + "=" + strconv.FormatInt(s.val, 10))
				}
			}
			out.WriteByte('\n')
			continue
		}
		k, _ := strconv.ParseInt(f[1], 10, 64)
		m := len(t)
		i, first := home(k, m), -1
		for j := 1; t[i].state != empty && !(t[i].state == live && t[i].key == k); j++ {
			if t[i].state == tombstone && first < 0 {
				first = i
			}
			i = (i + j) & (m - 1)
		}
		found := t[i].state == live
		switch {
		case f[0] == "get" && found:
			out.WriteString(strconv.FormatInt(t[i].val, 10) + "\n")
		case f[0] != "put" && !found:
			out.WriteString("missing\n")
		case f[0] == "del":
			t[i].state = tombstone
			nlive--
			ntomb++
			out.WriteString("deleted\n")
		case found:
			t[i].val, _ = strconv.ParseInt(f[2], 10, 64)
			out.WriteString("updated\n")
		default:
			v, _ := strconv.ParseInt(f[2], 10, 64)
			if 4*(nlive+ntomb+1) > 3*m {
				size := 8
				for size < 2*(nlive+1) {
					size *= 2
				}
				n := make([]slot, size)
				for _, s := range t {
					if s.state == live {
						place(n, s.key, s.val)
					}
				}
				place(n, k, v)
				t, ntomb = n, 0
			} else {
				if first >= 0 {
					i = first
					ntomb--
				}
				t[i] = slot{live, k, v}
			}
			nlive++
			out.WriteString("inserted\n")
		}
	}
}
