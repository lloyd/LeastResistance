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

const maxDay = 100000

type editor struct {
	client *liftlog.Client
	token  string
	me     int64
}

func (ed *editor) workouts(first, last int64) ([]liftlog.Workout, error) {
	var items []liftlog.Workout
	cursor := ""
	for {
		page, err := ed.client.@@ll_workouts_list(«ed.token, ed.me, first, last, cursor, 50»)
		if err != nil {
			return nil, err
		}
		items = append(items, page.Items...)
		if cursor = page.Next; cursor == "" {
			return items, nil
		}
	}
}

type spot struct {
	day   int64
	title string
}

func (ed *editor) shift(first, last, n int64) ([]string, error) {
	head := fmt.Sprintf("shift %d %d %d", first, last, n)
	todo, err := ed.workouts(first, last)
	if errors.Is(err, liftlog.ErrInvalid) {
		return []string{head + ": bad range"}, nil
	}
	if err != nil {
		return nil, err
	}
	// Where each workout that could clash is now: those being moved and those
	// already on a day they could move to.
	at := map[int64]spot{}
	for _, w := range todo {
		at[w.ID] = spot{w.Day, w.Title}
	}
	lo, hi := max(0, first+n), min(maxDay, last+n)
	if lo <= hi {
		near, err := ed.workouts(lo, hi)
		if err != nil {
			return nil, err
		}
		for _, w := range near {
			at[w.ID] = spot{w.Day, w.Title}
		}
	}
	sort.Slice(todo, func(i, j int) bool {
		a, b := todo[i], todo[j]
		if n > 0 {
			a, b = b, a
		}
		if a.Day != b.Day {
			return a.Day < b.Day
		}
		return a.ID < b.ID
	})
	var out []string
	moved := 0
	for _, w := range todo {
		to := w.Day + n
		if to < 0 || to > maxDay {
			out = append(out, fmt.Sprintf("kept %d: bad day", w.ID))
			continue
		}
		var clash int64
		for k, x := range at {
			if k != w.ID && x == (spot{to, w.Title}) && (clash == 0 || k < clash) {
				clash = k
			}
		}
		if clash != 0 {
			out = append(out, fmt.Sprintf("kept %d: clash with %d", w.ID, clash))
			continue
		}
		if err := ed.client.@@ll_workout_move(«ed.token, w.ID, to»); err != nil {
			return nil, err
		}
		at[w.ID] = spot{to, w.Title}
		moved++
		out = append(out, fmt.Sprintf("moved %d %d to %d", w.ID, w.Day, to))
	}
	return append(out, fmt.Sprintf("%s: %d moved, %d kept", head, moved, len(todo)-moved)), nil
}

func (ed *editor) tags(key string, tags []string) (string, error) {
	w, err := ed.client.@@ll_workout_find(«ed.token, ed.me, key»)
	if errors.Is(err, liftlog.ErrNotFound) || errors.Is(err, liftlog.ErrInvalid) {
		return key + ": no such workout", nil
	}
	if err != nil {
		return "", err
	}
	want := map[string]bool{}
	var wanted []string
	for _, t := range tags {
		if !want[t] {
			want[t] = true
			wanted = append(wanted, t)
		}
	}
	if len(wanted) > 8 {
		return key + ": too many tags", nil
	}
	current, err := ed.client.@@ll_workout_tags(«ed.token, w.ID»)
	if err != nil {
		return "", err
	}
	have := map[string]bool{}
	var changes []string
	// Removing first keeps the workout under its limit of 8 tags.
	for _, t := range current {
		have[t] = true
		if !want[t] {
			if err := ed.client.@@ll_workout_untag(«ed.token, w.ID, t»); err != nil {
				return "", err
			}
			changes = append(changes, "-"+t)
		}
	}
	sort.Strings(wanted)
	for _, t := range wanted {
		if !have[t] {
			if err := ed.client.@@ll_workout_tag(«ed.token, w.ID, t»); err != nil {
				return "", err
			}
			changes = append(changes, "+"+t)
		}
	}
	if len(changes) == 0 {
		return key + ": unchanged", nil
	}
	return key + ": " + strings.Join(changes, " "), nil
}

func (ed *editor) retag(old, tag string) (string, error) {
	// Read them all first: untagging shrinks the list under its cursors.
	var tagged []liftlog.Workout
	cursor := ""
	for {
		page, err := ed.client.@@ll_workouts_tagged(«ed.token, ed.me, old, cursor, 50»)
		if err != nil {
			return "", err
		}
		tagged = append(tagged, page.Items...)
		if cursor = page.Next; cursor == "" {
			break
		}
	}
	for _, w := range tagged {
		if err := ed.client.@@ll_workout_untag(«ed.token, w.ID, old»); err != nil {
			return "", err
		}
		err := ed.client.@@ll_workout_tag(«ed.token, w.ID, tag»)
		if err != nil && !errors.Is(err, liftlog.ErrConflict) {
			return "", err
		}
	}
	return fmt.Sprintf("retag %s %s: %d workouts", old, tag, len(tagged)), nil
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
	me, err := client.@@ll_whoami(«token»)
	if err != nil {
		panic(err)
	}
	ed := &editor{client, token, me}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		var out []string
		switch {
		case len(f) == 4 && f[0] == "shift":
			var n [3]int64
			for i := range n {
				n[i], _ = strconv.ParseInt(f[i+1], 10, 64)
			}
			out, err = ed.shift(n[0], n[1], n[2])
		case len(f) >= 2 && f[0] == "tags":
			var line string
			line, err = ed.tags(f[1], f[2:])
			out = []string{line}
		case len(f) == 3 && f[0] == "retag":
			var line string
			line, err = ed.retag(f[1], f[2])
			out = []string{line}
		}
		if err != nil {
			panic(err)
		}
		for _, x := range out {
			fmt.Fprintln(w, x)
		}
	}
}
