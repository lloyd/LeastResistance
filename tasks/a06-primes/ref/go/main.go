package main

import (
	"bufio"
	"fmt"
	"os"
	"strconv"
)

func main() {
	sc := bufio.NewScanner(os.Stdin)
	sc.Buffer(make([]byte, 1<<20), 1<<26)
	sc.Split(bufio.ScanWords)
	next := func() int {
		sc.Scan()
		v, _ := strconv.Atoi(sc.Text())
		return v
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	const N = 2000100
	comp := make([]bool, N)
	cnt := make([]int, N)
	primes := []int{}
	for i := 2; i < N; i++ {
		if !comp[i] {
			primes = append(primes, i)
			for j := i * i; j < N; j += i {
				comp[j] = true
			}
		}
		cnt[i] = len(primes)
	}
	for q := next(); q > 0; q-- {
		c := cnt[next()]
		fmt.Fprintln(out, c, primes[c]-primes[c-1])
	}
}
