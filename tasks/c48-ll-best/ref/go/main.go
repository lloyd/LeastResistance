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

type top struct {
	grams, reps, n int64
}

func best(client *liftlog.Client, token, handle string, first, last int64, w io.Writer) error {
	head := fmt.Sprintf("%s %d-%d:", handle, first, last)
	athlete, err := client.@@ll_athlete_find(«token, handle»)
	if errors.Is(err, liftlog.ErrNotFound) || errors.Is(err, liftlog.ErrInvalid) {
		fmt.Fprintln(w, head, "unknown")
		return nil
	}
	if err != nil {
		return err
	}
	var workouts []liftlog.Workout
	cursor := ""
	for {
		page, err := client.@@ll_workouts_list(«token, athlete.ID, first, last, cursor, 50»)
		switch {
		case errors.Is(err, liftlog.ErrInvalid):
			fmt.Fprintln(w, head, "bad range")
			return nil
		case errors.Is(err, liftlog.ErrDenied):
			fmt.Fprintln(w, head, "private")
			return nil
		case err != nil:
			return err
		}
		workouts = append(workouts, page.Items...)
		cursor = page.Next
		if cursor == "" {
			break
		}
	}
	var busy []int64
	for _, wo := range workouts {
		if wo.Sets > 0 {
			busy = append(busy, wo.ID)
		}
	}
	var sets []liftlog.Set
	for _, ids := range chunks(busy, 20) {
		got, err := client.@@ll_sets_for_workouts(«token, ids»)
		if err != nil {
			return err
		}
		sets = append(sets, got...)
	}
	tops := map[int64]*top{}
	var exerciseIDs []int64
	var volume int64
	for _, s := range sets {
		t := tops[s.Exercise]
		if t == nil {
			t = &top{grams: -1}
			tops[s.Exercise] = t
			exerciseIDs = append(exerciseIDs, s.Exercise)
		}
		if s.Grams > t.grams || (s.Grams == t.grams && s.Reps > t.reps) {
			t.grams, t.reps = s.Grams, s.Reps
		}
		t.n++
		volume += s.Grams * s.Reps
	}
	sort.Slice(exerciseIDs, func(i, j int) bool { return exerciseIDs[i] < exerciseIDs[j] })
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
	sort.Slice(exerciseIDs, func(i, j int) bool { return names[exerciseIDs[i]] < names[exerciseIDs[j]] })
	fmt.Fprintf(w, "%s %d workouts, %d sets, %s kg\n", head, len(workouts), len(sets), kg(volume))
	for _, e := range exerciseIDs {
		t := tops[e]
		fmt.Fprintf(w, "- %s %s x %d, %d sets\n", names[e], kg(t.grams), t.reps, t.n)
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
		if len(f) != 4 || f[0] != "best" {
			continue
		}
		first, _ := strconv.ParseInt(f[2], 10, 64)
		last, _ := strconv.ParseInt(f[3], 10, 64)
		if err := best(client, token, f[1], first, last, w); err != nil {
			panic(err)
		}
	}
}
