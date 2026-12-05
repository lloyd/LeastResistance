package main

import (
	"bufio"
	"os"
	"strconv"
)

func main() {
	in := bufio.NewReaderSize(os.Stdin, 1<<20)
	out := bufio.NewWriterSize(os.Stdout, 1<<20)
	defer out.Flush()
	readLine := func() []byte {
		line, _ := in.ReadSlice('\n')
		if len(line) > 0 && line[len(line)-1] == '\n' {
			return line[:len(line)-1]
		}
		return line
	}
	// ReadSlice fails on lines longer than its buffer, so long lines are
	// gathered piece by piece.
	readLong := func() []byte {
		var acc []byte
		for {
			line, err := in.ReadSlice('\n')
			if err == bufio.ErrBufferFull {
				acc = append(acc, line...)
				continue
			}
			acc = append(acc, line...)
			if len(acc) > 0 && acc[len(acc)-1] == '\n' {
				acc = acc[:len(acc)-1]
			}
			return acc
		}
	}
	q, _ := strconv.Atoi(string(readLine()))

	// Splicing one string copies the whole text on every edit; two stacks that
	// meet at the cursor make every edit cost only the characters it touches.
	// The text after the cursor is kept reversed, its first character last.
	var left, right []byte
	for range q {
		line := readLong()
		cmd := line[0]
		if cmd == 'i' {
			left = append(left, line[2:]...)
			continue
		}
		k, _ := strconv.Atoi(string(line[2:]))
		switch cmd {
		case 'l':
			k = min(k, len(left))
			for j := len(left) - 1; j >= len(left)-k; j-- {
				right = append(right, left[j])
			}
			left = left[:len(left)-k]
		case 'r':
			k = min(k, len(right))
			for j := len(right) - 1; j >= len(right)-k; j-- {
				left = append(left, right[j])
			}
			right = right[:len(right)-k]
		case 'b':
			left = left[:len(left)-min(k, len(left))]
		case 'd':
			right = right[:len(right)-min(k, len(right))]
		default:
			k = min(k, len(right))
			for j := len(right) - 1; j >= len(right)-k; j-- {
				out.WriteByte(right[j])
			}
			out.WriteByte('\n')
		}
	}
	out.Write(left)
	for j := len(right) - 1; j >= 0; j-- {
		out.WriteByte(right[j])
	}
	out.WriteByte('\n')
}
