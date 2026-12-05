package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Scan()
	q, _ := strconv.Atoi(sc.Text())

	// A slice would make every lookup by name and every insertion in the
	// middle O(n); a linked list over slots, found through a map, makes each
	// command O(1). Slot 0 is the sentinel before the first track and after
	// the last; a name keeps its slot after deletion.
	slot := make(map[string]int32, q)
	names := []string{""}
	nxt := make([]int32, q+1)
	prv := make([]int32, q+1)
	slotOf := func(name string) int32 {
		s, ok := slot[name]
		if !ok {
			s = int32(len(names))
			names = append(names, name)
			slot[name] = s
		}
		return s
	}
	linkAfter := func(x, y int32) {
		z := nxt[y]
		nxt[y], prv[x], nxt[x], prv[z] = x, y, z, x
	}
	unlink := func(x int32) {
		nxt[prv[x]] = nxt[x]
		prv[nxt[x]] = prv[x]
	}

	out := bufio.NewWriterSize(os.Stdout, 1<<16)
	defer out.Flush()
	for range q {
		sc.Scan()
		cmd := strings.Fields(sc.Text())
		x := slotOf(cmd[1])
		switch cmd[0] {
		case "add":
			linkAfter(x, prv[0])
		case "ins":
			linkAfter(x, slot[cmd[2]])
		case "del":
			unlink(x)
		case "mv":
			if y := slot[cmd[2]]; prv[x] != y {
				unlink(x)
				linkAfter(x, y)
			}
		case "top":
			unlink(x)
			linkAfter(x, 0)
		default:
			k, _ := strconv.Atoi(cmd[2])
			for i, s := 0, x; s != 0 && i < k; i, s = i+1, nxt[s] {
				if i > 0 {
					out.WriteByte(' ')
				}
				out.WriteString(names[s])
			}
			out.WriteByte('\n')
		}
	}
	count := 0
	for s := nxt[0]; s != 0; s = nxt[s] {
		count++
	}
	out.WriteString(strconv.Itoa(count))
	out.WriteByte('\n')
	for s := nxt[0]; s != 0; s = nxt[s] {
		out.WriteString(names[s])
		out.WriteByte('\n')
	}
}
