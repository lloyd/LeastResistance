package main

import (
	"bufio"
	"bytes"
	"io"
	"math/bits"
	"os"
	"strconv"
	"strings"
)

var jumpWords = [4]uint64{0x180EC6D33CFD0ABA, 0xD5A61266F0C9392C, 0xA9582618E03FC9AA, 0x39ABDC4529B1661C}

type xoshiro struct{ s [4]uint64 }

func (g *xoshiro) seed(x uint64) {
	for i := range g.s {
		x += 0x9E3779B97F4A7C15
		z := (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9
		z = (z ^ (z >> 27)) * 0x94D049BB133111EB
		g.s[i] = z ^ (z >> 31)
	}
}

func (g *xoshiro) next() uint64 {
	s := &g.s
	result := bits.RotateLeft64(s[1]*5, 7) * 9
	t := s[1] << 17
	s[2] ^= s[0]
	s[3] ^= s[1]
	s[1] ^= s[2]
	s[0] ^= s[3]
	s[2] ^= t
	s[3] = bits.RotateLeft64(s[3], 45)
	return result
}

func (g *xoshiro) jump() {
	var acc [4]uint64
	for _, word := range jumpWords {
		for b := 0; b < 64; b++ {
			if word>>b&1 == 1 {
				for i := range acc {
					acc[i] ^= g.s[i]
				}
			}
			g.next()
		}
	}
	g.s = acc
}

func (g *xoshiro) rangeOf(lo, hi int64) int64 {
	span := uint64(hi) - uint64(lo) + 1
	if span == 0 {
		return int64(g.next())
	}
	high, low := bits.Mul64(g.next(), span)
	if low < span {
		t := -span % span
		for low < t {
			high, low = bits.Mul64(g.next(), span)
		}
	}
	return int64(uint64(lo) + high)
}

func fnv(data []byte) uint64 {
	h := uint64(0xCBF29CE484222325)
	for _, c := range data {
		h = (h ^ uint64(c)) * 0x100000001B3
	}
	return h
}

func main() {
	data, err := io.ReadAll(os.Stdin)
	if err != nil {
		return
	}
	// Lines end at line feeds only; hashed text keeps every other byte.
	lines := bytes.Split(data, []byte("\n"))
	var g xoshiro
	s, _ := strconv.ParseUint(string(lines[0]), 10, 64)
	g.seed(s)
	n, _ := strconv.Atoi(string(lines[1]))
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, line := range lines[2 : 2+n] {
		op, arg, _ := bytes.Cut(line, []byte(" "))
		switch string(op) {
		case "next":
			k, _ := strconv.Atoi(string(arg))
			r := make([]string, k)
			for i := range r {
				r[i] = strconv.FormatInt(int64(g.next()), 10)
			}
			out.WriteString(strings.Join(r, " ") + "\n")
		case "hash":
			out.WriteString(strconv.FormatUint(fnv(arg), 10) + "\n")
		case "reseed":
			g.seed(fnv(arg))
		case "jump":
			g.jump()
		case "range":
			f := strings.Fields(string(arg))
			lo, _ := strconv.ParseInt(f[0], 10, 64)
			hi, _ := strconv.ParseInt(f[1], 10, 64)
			out.WriteString(strconv.FormatInt(g.rangeOf(lo, hi), 10) + "\n")
		default:
			k, _ := strconv.Atoi(string(arg))
			a := make([]int, k)
			for i := range a {
				a[i] = i
			}
			for i := k - 1; i > 0; i-- {
				j := g.rangeOf(0, int64(i))
				a[i], a[j] = a[j], a[i]
			}
			r := make([]string, k)
			for i, v := range a {
				r[i] = strconv.Itoa(v)
			}
			out.WriteString(strings.Join(r, " ") + "\n")
		}
	}
}
