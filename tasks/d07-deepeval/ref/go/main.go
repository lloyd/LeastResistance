package main

import (
	"bufio"
	"io"
	"os"
	"strconv"
)

const M = 1000003

type frame struct {
	op         byte
	acc, count int64
}

func fold(op byte, acc, v int64) int64 {
	switch op {
	case '+':
		return (acc + v) % M
	case '*':
		return acc * v % M
	case '-':
		return ((acc-v)%M + M) % M
	case 'a':
		return max(acc, v)
	default:
		return min(acc, v)
	}
}

// evaluate keeps open expressions on an explicit stack; Go's goroutine stacks
// would grow to fit recursion, but the loop is just as short.
func evaluate(line []byte, stack []frame) (int64, []frame) {
	stack = stack[:0]
	var result int64
	i, e := 0, len(line)
	for i < e {
		c := line[i]
		if c == ' ' {
			i++
			continue
		}
		if c == '(' {
			op := line[i+1]
			if op == 'm' {
				op = line[i+2]
				i += 4
			} else {
				i += 2
			}
			stack = append(stack, frame{op: op})
			continue
		}
		var v int64
		for i < e && line[i] >= '0' && line[i] <= '9' {
			v = v*10 + int64(line[i]-'0')
			i++
		}
		for {
			if len(stack) == 0 {
				result = v
				break
			}
			top := &stack[len(stack)-1]
			if top.count == 0 {
				top.acc = v
			} else {
				top.acc = fold(top.op, top.acc, v)
			}
			top.count++
			if i >= e || line[i] != ')' {
				break
			}
			i++
			v = top.acc
			if top.op == '-' && top.count == 1 {
				v = (M - v) % M
			}
			stack = stack[:len(stack)-1]
		}
	}
	return result, stack
}

func main() {
	data, _ := io.ReadAll(bufio.NewReader(os.Stdin))
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	nl := 0
	for data[nl] != '\n' {
		nl++
	}
	t, _ := strconv.Atoi(string(data[:nl]))
	pos := nl + 1
	var stack []frame
	for range t {
		end := pos
		for data[end] != '\n' {
			end++
		}
		var v int64
		v, stack = evaluate(data[pos:end], stack)
		out.WriteString(strconv.FormatInt(v, 10))
		out.WriteByte('\n')
		pos = end + 1
	}
}
