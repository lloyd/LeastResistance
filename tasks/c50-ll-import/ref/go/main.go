package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/liftlog"
)

// session makes calls with a token, riding out the rate limit, expired
// tokens and retryable trouble, which on this site never takes effect.
type session struct {
	client           *liftlog.Client
	handle, password string
	token            string
}

func call[T any](s *session, fn func(token string) (T, error)) (T, error) {
	for {
		v, err := fn(s.token)
		switch {
		case errors.Is(err, liftlog.ErrRateLimited):
			ticks, err := call(s, func(token string) (int64, error) { return s.client.@@ll_retry_after(«token») })
			if err != nil {
				return v, err
			}
			if ticks > 0 {
				if _, err := call(s, func(token string) (bool, error) { return true, s.client.@@ll_wait(«token, ticks») }); err != nil {
					return v, err
				}
			}
		case errors.Is(err, liftlog.ErrExpired):
			if s.token, err = s.client.@@ll_login(«s.handle, s.password»); err != nil {
				return v, err
			}
		case errors.Is(err, liftlog.ErrRetryable):
		default:
			return v, err
		}
	}
}

type set struct {
	name        string
	grams, reps int64
}

type workout struct {
	key, title string
	day        int64
	sets       []set
}

func parse(lines []string) []workout {
	var out []workout
	for _, line := range lines {
		f := strings.Fields(line)
		if len(f) == 4 && f[0] == "workout" {
			day, _ := strconv.ParseInt(f[2], 10, 64)
			out = append(out, workout{key: f[1], day: day, title: f[3]})
		} else if len(f) == 4 && f[0] == "set" && len(out) > 0 {
			grams, _ := strconv.ParseInt(f[2], 10, 64)
			reps, _ := strconv.ParseInt(f[3], 10, 64)
			out[len(out)-1].sets = append(out[len(out)-1].sets, set{f[1], grams, reps})
		}
	}
	return out
}

type importer struct {
	s         *session
	me        int64
	exercises map[string]int64
}

// exerciseID returns the exercise's id, or 0 if no exercise has the name.
func (im *importer) exerciseID(name string) (int64, error) {
	if id, ok := im.exercises[name]; ok {
		return id, nil
	}
	e, err := call(im.s, func(token string) (liftlog.Exercise, error) { return im.s.client.@@ll_exercise_find(«token, name») })
	if err != nil && !errors.Is(err, liftlog.ErrNotFound) && !errors.Is(err, liftlog.ErrInvalid) {
		return 0, err
	}
	im.exercises[name] = e.ID
	return e.ID, nil
}

// run imports one workout and returns the line to print for it.
func (im *importer) run(w workout) (string, bool, error) {
	s, client, key := im.s, im.s.client, w.key
	found, err := call(s, func(token string) (liftlog.Workout, error) { return client.@@ll_workout_find(«token, im.me, key») })
	switch {
	case err == nil:
		return fmt.Sprintf("%s: exists as %d", key, found.ID), false, nil
	case errors.Is(err, liftlog.ErrInvalid):
		return key + ": invalid", false, nil
	case !errors.Is(err, liftlog.ErrNotFound):
		return "", false, err
	}
	if len(w.sets) == 0 {
		return key + ": empty", false, nil
	}
	ids := make([]int64, len(w.sets))
	for i, x := range w.sets {
		if ids[i], err = im.exerciseID(x.name); err != nil {
			return "", false, err
		}
		if ids[i] == 0 {
			return key + ": unknown exercise " + x.name, false, nil
		}
	}
	upload, err := call(s, func(token string) (int64, error) { return client.@@ll_upload_begin(«token, w.day, w.title, key») })
	if errors.Is(err, liftlog.ErrInvalid) {
		return key + ": invalid", false, nil
	}
	if err != nil {
		return "", false, err
	}
	for i, x := range w.sets {
		_, err := call(s, func(token string) (int64, error) { return client.@@ll_upload_add(«token, upload, ids[i], x.grams, x.reps») })
		if errors.Is(err, liftlog.ErrInvalid) {
			_, err = call(s, func(token string) (bool, error) { return true, client.@@ll_upload_abort(«token, upload») })
			return key + ": invalid", false, err
		}
		if err != nil {
			return "", false, err
		}
	}
	id, err := call(s, func(token string) (int64, error) { return client.@@ll_upload_commit(«token, upload») })
	return fmt.Sprintf("%s: imported as %d", key, id), true, err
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
	s := &session{client: client, handle: head[1], password: head[2], token: token}
	me, err := call(s, func(token string) (int64, error) { return client.@@ll_whoami(«token») })
	if err != nil {
		panic(err)
	}
	im := &importer{s: s, me: me, exercises: map[string]int64{}}
	imported := 0
	for _, wo := range parse(lines[1:]) {
		line, ok, err := im.run(wo)
		if err != nil {
			panic(err)
		}
		fmt.Fprintln(w, line)
		if ok {
			imported++
		}
	}
	fmt.Fprintf(w, "imported %d\n", imported)
}
