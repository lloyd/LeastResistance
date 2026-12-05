package main

import (
	"bufio"
	"encoding/hex"
	"os"
	"strconv"
	"strings"
)

func positions(w string, m uint64, k int) []uint64 {
	h1 := uint64(0xCBF29CE484222325)
	for i := 0; i < len(w); i++ {
		h1 = (h1 ^ uint64(w[i])) * 0x100000001B3
	}
	z := h1 + 0x9E3779B97F4A7C15
	z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9
	z = (z ^ (z >> 27)) * 0x94D049BB133111EB
	h2 := (z ^ (z >> 31)) | 1
	ps := make([]uint64, k)
	for i := range ps {
		ps[i] = (h1 + uint64(i)*h2) % m
	}
	return ps
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	head := strings.Fields(sc.Text())
	m, _ := strconv.ParseUint(head[0], 10, 64)
	k, _ := strconv.Atoi(head[1])
	q, _ := strconv.Atoi(head[2])
	bits := make([]byte, (m+7)/8)
	ones := 0
	for ; q > 0 && sc.Scan(); q-- {
		op, w, _ := strings.Cut(sc.Text(), " ")
		switch op {
		case "count":
			out.WriteString(strconv.Itoa(ones) + "\n")
		case "dump":
			out.WriteString(hex.EncodeToString(bits) + "\n")
		default:
			fresh, hit := 0, true
			for _, p := range positions(w, m, k) {
				bit := byte(1) << (p & 7)
				if bits[p>>3]&bit != 0 {
					continue
				}
				hit = false
				if op == "add" {
					bits[p>>3] |= bit
					fresh++
				}
			}
			switch {
			case op == "add":
				ones += fresh
				out.WriteString(strconv.Itoa(fresh) + "\n")
			case hit:
				out.WriteString("maybe\n")
			default:
				out.WriteString("no\n")
			}
		}
	}
}
