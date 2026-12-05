package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<20)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	sc.Scan()
	head := strings.Fields(sc.Text())
	capacity, _ := strconv.Atoi(head[0])
	q, _ := strconv.Atoi(head[1])
	// Node 0 is the sentinel: nxt[0] is the most recently used entry, prv[0] the least.
	keys, vals, prv, nxt := []int64{0}, []int64{0}, []int{0}, []int{0}
	where := map[int64]int{}
	unlink := func(i int) {
		nxt[prv[i]] = nxt[i]
		prv[nxt[i]] = prv[i]
	}
	toFront := func(i int) {
		prv[i], nxt[i] = 0, nxt[0]
		prv[nxt[0]] = i
		nxt[0] = i
	}
	evict := func() {
		for len(where) > capacity {
			i := prv[0]
			unlink(i)
			delete(where, keys[i])
			out.WriteString("evict " + strconv.FormatInt(keys[i], 10) + " " + strconv.FormatInt(vals[i], 10) + "\n")
		}
	}
	for ; q > 0 && sc.Scan(); q-- {
		f := strings.Fields(sc.Text())
		var k, v int64
		if len(f) > 1 {
			k, _ = strconv.ParseInt(f[1], 10, 64)
		}
		if len(f) > 2 {
			v, _ = strconv.ParseInt(f[2], 10, 64)
		}
		i, ok := where[k]
		switch {
		case f[0] == "put":
			if ok {
				vals[i] = v
				unlink(i)
			} else {
				i = len(keys)
				where[k] = i
				keys, vals, prv, nxt = append(keys, k), append(vals, v), append(prv, 0), append(nxt, 0)
			}
			toFront(i)
			evict()
		case f[0] == "cap":
			capacity = int(k)
			evict()
		case f[0] == "dump":
			out.WriteString("cache:")
			for i := nxt[0]; i != 0; i = nxt[i] {
				out.WriteString(" " + strconv.FormatInt(keys[i], 10) + "=" + strconv.FormatInt(vals[i], 10))
			}
			out.WriteByte('\n')
		case !ok:
			out.WriteString("miss\n")
		case f[0] == "del":
			unlink(i)
			delete(where, k)
			out.WriteString("deleted\n")
		default:
			if f[0] == "add" {
				vals[i] += v
			}
			if f[0] != "peek" {
				unlink(i)
				toFront(i)
			}
			out.WriteString(strconv.FormatInt(vals[i], 10) + "\n")
		}
	}
}
