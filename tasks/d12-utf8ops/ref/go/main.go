package main

import (
	"bufio"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"
	"unicode/utf8"
)

// strings.ToUpper and ToLower follow Unicode; only the 26 ASCII letters may change.
func asciiCase(s string, from, to byte) string {
	b := []byte(s)
	for i, c := range b {
		if c >= from && c <= from+25 {
			b[i] = c - from + to
		}
	}
	return string(b)
}

func run(cmd string) string {
	head, text, _ := strings.Cut(cmd, "\t")
	f := strings.Split(head, " ")
	args := make([]int, len(f))
	for i := 1; i < len(f); i++ {
		args[i], _ = strconv.Atoi(f[i])
	}
	switch f[0] {
	case "len":
		units := 0
		for _, r := range text {
			units++
			if r > 0xFFFF {
				units++
			}
		}
		return fmt.Sprintf("%d %d %d", len(text), utf8.RuneCountInString(text), units)
	case "rev":
		r := []rune(text)
		for i, j := 0, len(r)-1; i < j; i, j = i+1, j-1 {
			r[i], r[j] = r[j], r[i]
		}
		return string(r)
	case "upper":
		return asciiCase(text, 'a', 'A')
	case "lower":
		return asciiCase(text, 'A', 'a')
	case "sub":
		r := []rune(text)
		from := min(args[1], len(r))
		return string(r[from:min(from+args[2], len(r))])
	case "trunc":
		end := min(args[1], len(text))
		for end < len(text) && end > 0 && !utf8.RuneStart(text[end]) {
			end--
		}
		return text[:end]
	case "at":
		r := []rune(text)
		if args[1] >= len(r) {
			return "none"
		}
		return fmt.Sprintf("U+%04X", r[args[1]])
	case "pad":
		return strings.Repeat(".", max(0, args[1]-utf8.RuneCountInString(text))) + text
	}
	needle, hay, _ := strings.Cut(text, "\t")
	at := strings.Index(hay, needle)
	if at < 0 {
		return "-1"
	}
	return strconv.Itoa(utf8.RuneCountInString(hay[:at]))
}

func main() {
	// bufio.Scanner would reject lines over 64 KiB and drop a carriage return before each line feed.
	data, err := io.ReadAll(os.Stdin)
	if err != nil {
		return
	}
	lines := strings.Split(string(data), "\n")
	n, _ := strconv.Atoi(lines[0])
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, cmd := range lines[1 : 1+n] {
		out.WriteString(run(cmd))
		out.WriteByte('\n')
	}
}
