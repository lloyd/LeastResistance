package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"sort"
	"strconv"
	"strings"

	"lr/liftlog"
)

func kg(grams int64) string {
	return fmt.Sprintf("%d.%03d", grams/1000, grams%1000)
}

// chunks splits ids into consecutive runs of at most n.
func chunks(ids []int64, n int) [][]int64 {
	var out [][]int64
	for i := 0; i < len(ids); i += n {
		out = append(out, ids[i:min(i+n, len(ids))])
	}
	return out
}

type stats struct {
	workouts, sets, volume int64
	top                    *liftlog.Set
}

func better(s, t *liftlog.Set) bool {
	if s.Grams != t.Grams {
		return s.Grams > t.Grams
	}
	if s.Reps != t.Reps {
		return s.Reps > t.Reps
	}
	return s.ID < t.ID
}

func digest(client *liftlog.Client, token string, day int64, w io.Writer) error {
	var workouts []liftlog.Workout
	cursor := ""
	for {
		page, err := client.@@ll_feed(«token, cursor, 50»)
		if err != nil {
			return err
		}
		for _, wo := range page.Items {
			if wo.Day >= day {
				workouts = append(workouts, wo)
			}
		}
		cursor = page.Next
		// The feed runs latest first, so nothing after this page is recent enough.
		if cursor == "" || page.Items[len(page.Items)-1].Day < day {
			break
		}
	}
	all := map[int64]*stats{}
	owner := map[int64]int64{}
	var busy, athletes []int64
	for _, wo := range workouts {
		owner[wo.ID] = wo.Athlete
		if wo.Sets > 0 {
			busy = append(busy, wo.ID)
		}
		if all[wo.Athlete] == nil {
			all[wo.Athlete] = &stats{}
			athletes = append(athletes, wo.Athlete)
		}
		all[wo.Athlete].workouts++
	}
	seen := map[int64]bool{}
	var exerciseIDs []int64
	for _, ids := range chunks(busy, 20) {
		sets, err := client.@@ll_sets_for_workouts(«token, ids»)
		if err != nil {
			return err
		}
		for i := range sets {
			s := &sets[i]
			st := all[owner[s.Workout]]
			st.sets++
			st.volume += s.Grams * s.Reps
			if st.top == nil || better(s, st.top) {
				st.top = s
			}
			if !seen[s.Exercise] {
				seen[s.Exercise] = true
				exerciseIDs = append(exerciseIDs, s.Exercise)
			}
		}
	}
	sort.Slice(athletes, func(i, j int) bool { return athletes[i] < athletes[j] })
	sort.Slice(exerciseIDs, func(i, j int) bool { return exerciseIDs[i] < exerciseIDs[j] })
	handles := map[int64]string{}
	for _, ids := range chunks(athletes, 50) {
		got, err := client.@@ll_athletes_get_many(«token, ids»)
		if err != nil {
			return err
		}
		for _, a := range got {
			handles[a.ID] = a.Handle
		}
	}
	names := map[int64]string{}
	for _, ids := range chunks(exerciseIDs, 50) {
		got, err := client.@@ll_exercises_get_many(«token, ids»)
		if err != nil {
			return err
		}
		for _, e := range got {
			names[e.ID] = e.Name
		}
	}
	sort.Slice(athletes, func(i, j int) bool {
		a, b := all[athletes[i]], all[athletes[j]]
		if a.volume != b.volume {
			return a.volume > b.volume
		}
		return handles[athletes[i]] < handles[athletes[j]]
	})
	fmt.Fprintf(w, "digest %d: %d workouts from %d athletes\n", day, len(workouts), len(athletes))
	for _, a := range athletes {
		st := all[a]
		fmt.Fprintf(w, "%s %d workouts, %d sets, %s kg", handles[a], st.workouts, st.sets, kg(st.volume))
		if st.top != nil {
			fmt.Fprintf(w, ", best %s %s x %d", names[st.top.Exercise], kg(st.top.Grams), st.top.Reps)
		}
		fmt.Fprintln(w)
	}
	return nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	head := strings.Fields(lines[0])
	client := liftlog.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	token, err := client.@@ll_login(«head[1], head[2]»)
	if errors.Is(err, liftlog.ErrDenied) {
		fmt.Fprintln(w, "login denied")
		return
	}
	if err != nil {
		panic(err)
	}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) != 2 || f[0] != "digest" {
			continue
		}
		day, _ := strconv.ParseInt(f[1], 10, 64)
		if err := digest(client, token, day, w); err != nil {
			panic(err)
		}
	}
}
