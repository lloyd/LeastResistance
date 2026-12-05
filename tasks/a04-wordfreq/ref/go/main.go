package main

import (
	"bufio"
	"fmt"
	"io"
	"os"
	"slices"
	"strings"
)

func main() {
	in, _ := io.ReadAll(os.Stdin)
	first, text, _ := strings.Cut(string(in), "\n")
	var k int
	fmt.Sscan(first, &k)
	counts := map[string]int{}
	for _, w := range strings.FieldsFunc(strings.ToLower(text), func(r rune) bool { return r < 'a' || r > 'z' }) {
		counts[w]++
	}
	words := make([]string, 0, len(counts))
	for w := range counts {
		words = append(words, w)
	}
	slices.SortFunc(words, func(a, b string) int {
		if counts[a] != counts[b] {
			return counts[b] - counts[a]
		}
		return strings.Compare(a, b)
	})
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, w := range words[:min(k, len(words))] {
		fmt.Fprintln(out, w, counts[w])
	}
}
