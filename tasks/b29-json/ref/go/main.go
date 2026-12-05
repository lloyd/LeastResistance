package main

import (
	"fmt"
	"io"
	"os"
	"slices"
	"strconv"
	"strings"
	"unicode/utf8"
)

type fail struct {
	at  int
	msg string
}

var (
	s      string
	simple = map[byte]string{'"': "\"", '\\': "\\", '/': "/", 'b': "\b", 'f': "\f", 'n': "\n", 'r': "\r", 't': "\t"}
	short  = map[rune]string{'"': `\"`, '\\': `\\`, '\b': `\b`, '\f': `\f`, '\n': `\n`, '\r': `\r`, '\t': `\t`}
)

func unexpected(i int) {
	if i >= len(s) {
		panic(fail{i, "unexpected end of input"})
	}
	panic(fail{i, "unexpected character"})
}

func at(i int, c byte) bool { return i < len(s) && s[i] == c }

func isDigit(i int) bool { return i < len(s) && s[i] >= '0' && s[i] <= '9' }

func skipWs(i int) int {
	for i < len(s) && strings.IndexByte(" \t\n\r", s[i]) >= 0 {
		i++
	}
	return i
}

func quote(str string) string {
	var b strings.Builder
	b.WriteByte('"')
	for _, r := range str {
		switch {
		case short[r] != "":
			b.WriteString(short[r])
		case r >= 0x20 && r < 0x7f:
			b.WriteRune(r)
		case r < 0x10000:
			fmt.Fprintf(&b, `\u%04x`, r)
		default:
			r -= 0x10000
			fmt.Fprintf(&b, `\u%04x\u%04x`, 0xd800+(r>>10), 0xdc00+(r&0x3ff))
		}
	}
	b.WriteByte('"')
	return b.String()
}

// hex4 returns the code unit of a well-formed \u escape at i, or -1.
func hex4(i int) rune {
	if i+6 > len(s) || s[i:i+2] != `\u` {
		return -1
	}
	u, err := strconv.ParseUint(s[i+2:i+6], 16, 16)
	if err != nil {
		return -1
	}
	return rune(u)
}

func str(i int) (string, int) {
	var b []byte
	for i++; ; {
		j := i
		for j < len(s) && s[j] != '"' && s[j] != '\\' && s[j] >= 0x20 {
			j++
		}
		b = append(b, s[i:j]...)
		i = j
		switch {
		case i >= len(s):
			unexpected(i)
		case s[i] == '"':
			return string(b), i + 1
		case s[i] < 0x20:
			panic(fail{i, "control character in string"})
		}
		if i+1 < len(s) && simple[s[i+1]] != "" {
			b = append(b, simple[s[i+1]]...)
			i += 2
			continue
		}
		u := hex4(i)
		if u < 0 {
			panic(fail{i, "invalid escape"})
		}
		if u >= 0xd800 && u <= 0xdfff {
			lo := hex4(i + 6)
			if u >= 0xdc00 || lo < 0xdc00 || lo > 0xdfff {
				panic(fail{i, "invalid surrogate"})
			}
			u = 0x10000 + (u-0xd800)<<10 + (lo - 0xdc00)
			i += 6
		}
		b = utf8.AppendRune(b, u)
		i += 6
	}
}

func digits(i int) int {
	j := i
	for isDigit(j) {
		j++
	}
	if j == i {
		unexpected(i)
	}
	return j
}

func number(start int) (string, int) {
	neg := s[start] == '-'
	i := start
	if neg {
		i++
	}
	intStart := i
	if at(i, '0') {
		i++
	} else {
		i = digits(i)
	}
	mantissa, exp := s[intStart:i], int64(0)
	if at(i, '.') {
		j := digits(i + 1)
		mantissa += s[i+1 : j]
		exp -= int64(j - i - 1)
		i = j
	}
	if at(i, 'e') || at(i, 'E') {
		j := i + 1
		if at(j, '+') || at(j, '-') {
			j++
		}
		k := digits(j)
		e, _ := strconv.ParseInt(s[i+1:k], 10, 64)
		exp += e
		i = k
	}
	// The value is mantissa * 10^exp; compare it as a decimal string.
	sig := strings.TrimLeft(mantissa, "0")
	if sig == "" {
		return "0", i
	}
	trimmed := strings.TrimRight(sig, "0")
	exp += int64(len(sig) - len(trimmed))
	if exp < 0 {
		panic(fail{start, "number is not an integer"})
	}
	if int64(len(trimmed))+exp > 19 {
		panic(fail{start, "number out of range"})
	}
	text := trimmed + strings.Repeat("0", int(exp))
	limit := "9223372036854775807"
	if neg {
		limit = "9223372036854775808"
	}
	if len(text) == 19 && text > limit {
		panic(fail{start, "number out of range"})
	}
	if neg {
		text = "-" + text
	}
	return text, i
}

func value(i int) (string, int) {
	i = skipWs(i)
	switch {
	case at(i, '{'):
		members := map[string]string{}
		i = skipWs(i + 1)
		if at(i, '}') {
			return "{}", i + 1
		}
		for {
			i = skipWs(i)
			if !at(i, '"') {
				unexpected(i)
			}
			key, j := str(i)
			if _, dup := members[key]; dup {
				panic(fail{i, "duplicate key"})
			}
			i = skipWs(j)
			if !at(i, ':') {
				unexpected(i)
			}
			members[key], i = value(i + 1)
			i = skipWs(i)
			if at(i, '}') {
				keys := make([]string, 0, len(members))
				for k := range members {
					keys = append(keys, k)
				}
				slices.Sort(keys)
				parts := make([]string, len(keys))
				for n, k := range keys {
					parts[n] = quote(k) + ":" + members[k]
				}
				return "{" + strings.Join(parts, ",") + "}", i + 1
			}
			if !at(i, ',') {
				unexpected(i)
			}
			i++
		}
	case at(i, '['):
		var items []string
		i = skipWs(i + 1)
		if at(i, ']') {
			return "[]", i + 1
		}
		for {
			var item string
			item, i = value(i)
			items = append(items, item)
			i = skipWs(i)
			if at(i, ']') {
				return "[" + strings.Join(items, ",") + "]", i + 1
			}
			if !at(i, ',') {
				unexpected(i)
			}
			i++
		}
	case at(i, '"'):
		v, j := str(i)
		return quote(v), j
	case at(i, '-') || isDigit(i):
		return number(i)
	}
	for _, word := range []string{"true", "false", "null"} {
		if at(i, word[0]) {
			for k := range len(word) {
				if !at(i+k, word[k]) {
					unexpected(i + k)
				}
			}
			return word, i + len(word)
		}
	}
	unexpected(i)
	return "", 0
}

func main() {
	b, _ := io.ReadAll(os.Stdin)
	s = string(b)
	defer func() {
		if r := recover(); r != nil {
			f := r.(fail)
			fmt.Printf("error at offset %d: %s\n", f.at, f.msg)
		}
	}()
	out, end := value(0)
	if end = skipWs(end); end < len(s) {
		unexpected(end)
	}
	fmt.Println(out)
}
