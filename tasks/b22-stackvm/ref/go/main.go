package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
	"strings"
)

var pops = map[string]int{"pop": 1, "dup": 1, "neg": 1, "not": 1, "jz": 1, "jnz": 1, "store": 1, "print": 1,
	"swap": 2, "over": 2, "add": 2, "sub": 2, "mul": 2, "div": 2, "mod": 2, "eq": 2, "lt": 2, "gt": 2}

type frame struct {
	ret    int
	locals [8]int64
}

func b2i(b bool) int64 {
	if b {
		return 1
	}
	return 0
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	var n, limit int
	fmt.Sscan(sc.Text(), &n, &limit)
	ops := make([]string, n)
	args := make([]int64, n)
	for i := range ops {
		sc.Scan()
		f := strings.Fields(sc.Text())
		ops[i] = f[0]
		if len(f) > 1 {
			args[i], _ = strconv.ParseInt(f[1], 10, 64)
		}
	}
	var st []int64
	frames := []*frame{{}}
	pc, steps := 0, 0
	for pc < n {
		op, arg := ops[pc], args[pc]
		err := ""
		switch {
		case steps == limit:
			err = "step limit exceeded"
		case len(st) < pops[op]:
			err = "stack underflow"
		case (op == "div" || op == "mod") && st[len(st)-1] == 0:
			err = "division by zero"
		case (op == "push" || op == "dup" || op == "over" || op == "load") && len(st) == 1000:
			err = "stack overflow"
		case op == "call" && len(frames) == 256:
			err = "call stack overflow"
		case op == "ret" && len(frames) == 1:
			err = "call stack underflow"
		}
		if err != "" {
			fmt.Fprintf(out, "error: %s at %d\n", err, pc)
			break
		}
		steps++
		pc++
		top := len(st) - 1
		f := frames[len(frames)-1]
		switch op {
		case "halt":
			pc = n
		case "push":
			st = append(st, arg)
		case "pop":
			st = st[:top]
		case "dup":
			st = append(st, st[top])
		case "over":
			st = append(st, st[top-1])
		case "swap":
			st[top], st[top-1] = st[top-1], st[top]
		case "neg":
			st[top] = -st[top]
		case "not":
			st[top] = b2i(st[top] == 0)
		case "jmp":
			pc = int(arg)
		case "jz", "jnz":
			if (st[top] == 0) == (op == "jz") {
				pc = int(arg)
			}
			st = st[:top]
		case "call":
			frames = append(frames, &frame{ret: pc})
			pc = int(arg)
		case "ret":
			pc = f.ret
			frames = frames[:len(frames)-1]
		case "load":
			st = append(st, f.locals[arg])
		case "store":
			f.locals[arg] = st[top]
			st = st[:top]
		case "print":
			fmt.Fprintln(out, st[top])
			st = st[:top]
		default:
			a, b := st[top], st[top-1]
			st = st[:top]
			var r int64
			switch op {
			case "add":
				r = b + a
			case "sub":
				r = b - a
			case "mul":
				r = b * a
			case "div":
				r = b / a
			case "mod":
				r = b % a
			case "eq":
				r = b2i(b == a)
			case "lt":
				r = b2i(b < a)
			case "gt":
				r = b2i(b > a)
			}
			st[top-1] = r
		}
	}
	out.WriteString("stack:")
	for _, x := range st {
		fmt.Fprint(out, " ", x)
	}
	out.WriteString("\n")
}
