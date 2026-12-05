package main

import (
	"bufio"
	"os"
	"strconv"
	"strings"
)

type node struct {
	kids  [26]*node
	count int
	word  bool
}

var (
	root  = &node{}
	nodes = 1
)

func find(p string) *node {
	n := root
	for i := 0; n != nil && i < len(p); i++ {
		n = n.kids[p[i]-'a']
	}
	return n
}

func size(n *node) int {
	s := 1
	for _, c := range n.kids {
		if c != nil {
			s += size(c)
		}
	}
	return s
}

func remove(p string, k int) {
	n := root
	for i := 0; i < len(p); i++ {
		n.count -= k
		c := n.kids[p[i]-'a']
		if c.count == k {
			nodes -= size(c)
			n.kids[p[i]-'a'] = nil
			return
		}
		n = c
	}
	n.count -= k
	n.word = false
}

func ser(n *node, out *strings.Builder) {
	for i, c := range n.kids {
		if c == nil {
			continue
		}
		out.WriteByte(byte('a' + i))
		if c.word {
			out.WriteByte('*')
		}
		if c.count > 1 || !c.word {
			out.WriteByte('(')
			ser(c, out)
			out.WriteByte(')')
		}
	}
}

func list(n *node, s []byte, left *int, out *[]string) {
	if n.word {
		*out = append(*out, string(s))
		*left--
	}
	for i, c := range n.kids {
		if *left == 0 {
			return
		}
		if c != nil {
			list(c, append(s, byte('a'+i)), left, out)
		}
	}
}

func main() {
	sc := bufio.NewScanner(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	sc.Scan()
	for sc.Scan() {
		f := append(strings.Fields(sc.Text()), "", "")
		op, a, b := f[0], f[1], f[2]
		switch op {
		case "insert":
			if f := find(a); f != nil && f.word {
				w.WriteString("exists\n")
				continue
			}
			n := root
			for i := 0; i < len(a); i++ {
				n.count++
				if n.kids[a[i]-'a'] == nil {
					n.kids[a[i]-'a'] = &node{}
					nodes++
				}
				n = n.kids[a[i]-'a']
			}
			n.count++
			n.word = true
			w.WriteString("added\n")
		case "delete":
			if f := find(a); f != nil && f.word {
				remove(a, 1)
				w.WriteString("deleted\n")
			} else {
				w.WriteString("missing\n")
			}
		case "prune", "count":
			k := 0
			if f := find(a); f != nil {
				k = f.count
			}
			if op == "prune" && k > 0 {
				if a == "" {
					root, nodes = &node{}, 1
				} else {
					remove(a, k)
				}
			}
			w.WriteString(strconv.Itoa(k) + "\n")
		case "list":
			var words []string
			if f := find(b); f != nil {
				left, _ := strconv.Atoi(a)
				list(f, []byte(b), &left, &words)
			}
			if len(words) == 0 {
				words = []string{"none"}
			}
			w.WriteString(strings.Join(words, " ") + "\n")
		case "nodes":
			w.WriteString(strconv.Itoa(nodes) + "\n")
		default:
			var sb strings.Builder
			ser(root, &sb)
			w.WriteString(strings.TrimSpace("trie: "+sb.String()) + "\n")
		}
	}
}
