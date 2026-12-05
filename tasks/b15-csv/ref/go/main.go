package main

import (
	"bytes"
	"fmt"
	"io"
	"os"
)

type fail struct {
	at  int
	msg string
}

func encode(f []byte, alone bool) []byte {
	if (alone && len(f) == 0) || bytes.ContainsAny(f, ",\"\r\n") {
		return append(append([]byte{'"'}, bytes.ReplaceAll(f, []byte(`"`), []byte(`""`))...), '"')
	}
	return f
}

func parse(s []byte) ([]byte, *fail) {
	var out []byte
	i, width := 0, -1
	for i < len(s) {
		start := i
		var fields [][]byte
		for {
			var field []byte
			if s[i] == '"' {
				q := i
				i++
				for {
					j := bytes.IndexByte(s[i:], '"')
					if j < 0 {
						return nil, &fail{q, "unterminated quoted field"}
					}
					field = append(field, s[i:i+j]...)
					i += j + 1
					if i == len(s) || s[i] != '"' {
						break
					}
					field = append(field, '"')
					i++
				}
				if !bytes.HasPrefix(s[i:], []byte(",")) && !bytes.HasPrefix(s[i:], []byte("\n")) &&
					!bytes.HasPrefix(s[i:], []byte("\r\n")) {
					return nil, &fail{i, "expected comma or line break after closing quote"}
				}
			} else {
				j := i + bytes.IndexAny(s[i:], ",\n\r\"")
				switch {
				case s[j] == '"':
					return nil, &fail{j, "quote in unquoted field"}
				case s[j] == '\r' && s[j+1] != '\n':
					return nil, &fail{j, "bare CR"}
				}
				field, i = s[i:j], j
			}
			fields = append(fields, field)
			i++
			if s[i-1] != ',' {
				if s[i-1] == '\r' {
					i++
				}
				break
			}
		}
		if width < 0 {
			width = len(fields)
		} else if len(fields) != width {
			return nil, &fail{start, fmt.Sprintf("expected %d fields, found %d", width, len(fields))}
		}
		for k, f := range fields {
			if k > 0 {
				out = append(out, ',')
			}
			out = append(out, encode(f, len(fields) == 1)...)
		}
		out = append(out, '\n')
	}
	return out, nil
}

func main() {
	s, _ := io.ReadAll(os.Stdin)
	out, err := parse(s)
	if err != nil {
		line := bytes.Count(s[:err.at], []byte("\n")) + 1
		col := err.at - bytes.LastIndexByte(s[:err.at], '\n')
		fmt.Printf("error at line %d, column %d: %s\n", line, col, err.msg)
		return
	}
	os.Stdout.Write(out)
}
