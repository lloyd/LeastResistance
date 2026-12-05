package main

import (
	"bufio"
	"os"
	"strconv"
)

func main() {
	in := bufio.NewReaderSize(os.Stdin, 1<<16)
	readInt := func() int64 {
		var v int64
		c, _ := in.ReadByte()
		for c < '0' {
			c, _ = in.ReadByte()
		}
		for c >= '0' && c <= '9' {
			v = v*10 + int64(c-'0')
			c, _ = in.ReadByte()
		}
		return v
	}
	n := int(readInt())
	q := readInt()
	arrive := make([]int64, n)
	rem := make([]int64, n)
	for i := range n {
		arrive[i] = readInt()
		rem[i] = readInt()
	}

	out := bufio.NewWriterSize(os.Stdout, 1<<16)
	defer out.Flush()
	// Re-slicing the front off keeps popping O(1); append reuses or grows the backing array.
	queue := make([]int, 0, n)
	nxt, done := 0, 0
	var t int64
	buf := make([]byte, 0, 32)
	for done < n {
		for nxt < n && arrive[nxt] <= t {
			queue = append(queue, nxt)
			nxt++
		}
		if len(queue) == 0 {
			t = arrive[nxt]
			continue
		}
		j := queue[0]
		queue = queue[1:]
		r := min(q, rem[j])
		t += r
		rem[j] -= r
		for nxt < n && arrive[nxt] <= t {
			queue = append(queue, nxt)
			nxt++
		}
		if rem[j] > 0 {
			queue = append(queue, j)
		} else {
			done++
			buf = strconv.AppendInt(buf[:0], int64(j+1), 10)
			buf = append(buf, ' ')
			buf = strconv.AppendInt(buf, t, 10)
			buf = append(buf, '\n')
			out.Write(buf)
		}
	}
}
