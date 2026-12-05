package main

import (
	"bufio"
	"fmt"
	"math"
	"math/bits"
	"os"
	"strconv"
	"strings"
)

func b2u(c bool) uint64 {
	if c {
		return 1
	}
	return 0
}

// Go's / and % truncate, which is div and mod; floor division adjusts them.
func fdiv(a, b int64) int64 {
	q := a / b
	if a%b != 0 && (a < 0) != (b < 0) {
		q--
	}
	return q
}

func mulhs(a, b uint64) uint64 {
	hi, _ := bits.Mul64(a, b)
	if int64(a) < 0 {
		hi -= b
	}
	if int64(b) < 0 {
		hi -= a
	}
	return hi
}

func mulv(a, b int64) bool {
	if a == 0 || b == 0 {
		return false
	}
	if b == -1 {
		return a == math.MinInt64
	}
	r := a * b
	return r/b != a
}

var ops = map[string]func(a, b uint64) uint64{
	"add":   func(a, b uint64) uint64 { return a + b },
	"sub":   func(a, b uint64) uint64 { return a - b },
	"mul":   func(a, b uint64) uint64 { return a * b },
	"div":   func(a, b uint64) uint64 { return uint64(int64(a) / int64(b)) },
	"mod":   func(a, b uint64) uint64 { return uint64(int64(a) % int64(b)) },
	"fdiv":  func(a, b uint64) uint64 { return uint64(fdiv(int64(a), int64(b))) },
	"fmod":  func(a, b uint64) uint64 { return uint64(int64(a) - int64(b)*fdiv(int64(a), int64(b))) },
	"udiv":  func(a, b uint64) uint64 { return a / b },
	"umod":  func(a, b uint64) uint64 { return a % b },
	"and":   func(a, b uint64) uint64 { return a & b },
	"or":    func(a, b uint64) uint64 { return a | b },
	"xor":   func(a, b uint64) uint64 { return a ^ b },
	"shl":   func(a, b uint64) uint64 { return a << (b & 63) },
	"shr":   func(a, b uint64) uint64 { return a >> (b & 63) },
	"sar":   func(a, b uint64) uint64 { return uint64(int64(a) >> (b & 63)) },
	"rotl":  func(a, b uint64) uint64 { return bits.RotateLeft64(a, int(b&63)) },
	"lt":    func(a, b uint64) uint64 { return b2u(int64(a) < int64(b)) },
	"ult":   func(a, b uint64) uint64 { return b2u(a < b) },
	"mulhu": func(a, b uint64) uint64 { hi, _ := bits.Mul64(a, b); return hi },
	"mulhs": mulhs,
	"addv": func(a, b uint64) uint64 {
		r := a + b
		return b2u(int64((a^r)&(b^r)) < 0)
	},
	"subv": func(a, b uint64) uint64 {
		r := a - b
		return b2u(int64((a^b)&(a^r)) < 0)
	},
	"mulv": func(a, b uint64) uint64 { return b2u(mulv(int64(a), int64(b))) },
}

var divs = map[string]bool{"div": true, "mod": true, "fdiv": true, "fmod": true, "udiv": true, "umod": true}

func literal(tok string) uint64 {
	if strings.HasPrefix(tok, "0x") {
		v, _ := strconv.ParseUint(tok[2:], 16, 64)
		return v
	}
	if strings.HasPrefix(tok, "-") {
		v, _ := strconv.ParseInt(tok, 10, 64)
		return uint64(v)
	}
	v, _ := strconv.ParseUint(tok, 10, 64)
	return v
}

func run(line string) string {
	st := []uint64{}
	for _, tok := range strings.Split(line, " ") {
		n := len(st)
		if f, ok := ops[tok]; ok {
			a, b := st[n-2], st[n-1]
			if b == 0 && divs[tok] {
				return "error"
			}
			st = append(st[:n-2], f(a, b))
			continue
		}
		switch tok {
		case "neg":
			st[n-1] = -st[n-1]
		case "not":
			st[n-1] = ^st[n-1]
		case "dup":
			st = append(st, st[n-1])
		case "drop":
			st = st[:n-1]
		case "swap":
			st[n-1], st[n-2] = st[n-2], st[n-1]
		case "over":
			st = append(st, st[n-2])
		default:
			st = append(st, literal(tok))
		}
	}
	v := st[len(st)-1]
	return fmt.Sprintf("%d %d %016x", int64(v), v, v)
}

func main() {
	in := bufio.NewReader(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	var n int
	if _, err := fmt.Fscanln(in, &n); err != nil {
		return
	}
	for i := 0; i < n; i++ {
		line, _ := in.ReadString('\n')
		fmt.Fprintln(out, run(strings.TrimSuffix(line, "\n")))
	}
}
