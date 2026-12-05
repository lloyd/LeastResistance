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

const attempts = 3

// errBroken means the upload failed for good and must be aborted.
var errBroken = errors.New("upload broken")

// session makes calls with a token, riding out the rate limit and expired tokens.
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
	client    *liftlog.Client
	me        int64
	exercises map[string]int64
}

func (im *importer) uploads() ([]liftlog.Upload, error) {
	var items []liftlog.Upload
	cursor := ""
	for {
		page, err := call(im.s, func(token string) (liftlog.Page[liftlog.Upload], error) {
			return im.client.@@ll_uploads_list(«token, cursor, 50»)
		})
		if err != nil {
			return nil, err
		}
		items = append(items, page.Items...)
		cursor = page.Next
		if cursor == "" {
			return items, nil
		}
	}
}

func (im *importer) abort(upload int64) error {
	_, err := call(im.s, func(token string) (bool, error) { return true, im.client.@@ll_upload_abort(«token, upload») })
	return err
}

func (im *importer) begin(w workout) (int64, error) {
	lost := false
	for {
		id, err := call(im.s, func(token string) (int64, error) {
			return im.client.@@ll_upload_begin(«token, w.day, w.title, w.key»)
		})
		switch {
		case errors.Is(err, liftlog.ErrRetryable):
			lost = true
		case errors.Is(err, liftlog.ErrConflict) && lost:
			// Only an earlier attempt whose answer was lost holds the key now.
			ups, err := im.uploads()
			if err != nil {
				return 0, err
			}
			for _, u := range ups {
				if u.Key == w.key && u.State == "open" {
					return u.ID, nil
				}
			}
			return 0, errors.New("lost upload not found")
		default:
			return id, err
		}
	}
}

func (im *importer) add(upload, have, exercise int64, x set) error {
	for {
		_, err := call(im.s, func(token string) (int64, error) {
			return im.client.@@ll_upload_add(«token, upload, exercise, x.grams, x.reps»)
		})
		if errors.Is(err, liftlog.ErrFailed) {
			return errBroken
		}
		if !errors.Is(err, liftlog.ErrRetryable) {
			return err
		}
		u, err := call(im.s, func(token string) (liftlog.Upload, error) { return im.client.@@ll_upload_get(«token, upload») })
		if err != nil {
			return err
		}
		if u.Lines == have+1 {
			return nil
		}
	}
}

func (im *importer) commit(upload int64) (int64, error) {
	retried := false
	for {
		id, err := call(im.s, func(token string) (int64, error) { return im.client.@@ll_upload_commit(«token, upload») })
		switch {
		case errors.Is(err, liftlog.ErrFailed):
			return 0, errBroken
		case errors.Is(err, liftlog.ErrRetryable):
			retried = true
		case errors.Is(err, liftlog.ErrConflict) && retried:
			u, err := call(im.s, func(token string) (liftlog.Upload, error) { return im.client.@@ll_upload_get(«token, upload») })
			return u.Workout, err
		default:
			return id, err
		}
	}
}

// attempt makes one upload of the workout, aborting it if it goes wrong.
func (im *importer) attempt(w workout, ids []int64) (int64, error) {
	upload, err := im.begin(w)
	if err != nil {
		return 0, err
	}
	for i, x := range w.sets {
		if err = im.add(upload, int64(i), ids[i], x); err != nil {
			break
		}
	}
	var id int64
	if err == nil {
		id, err = im.commit(upload)
	}
	if errors.Is(err, errBroken) || errors.Is(err, liftlog.ErrInvalid) {
		if aerr := im.abort(upload); aerr != nil {
			return 0, aerr
		}
	}
	return id, err
}

// exerciseID returns the exercise's id, or 0 if no exercise has the name.
func (im *importer) exerciseID(name string) (int64, error) {
	if id, ok := im.exercises[name]; ok {
		return id, nil
	}
	e, err := call(im.s, func(token string) (liftlog.Exercise, error) { return im.client.@@ll_exercise_find(«token, name») })
	if err != nil && !errors.Is(err, liftlog.ErrNotFound) && !errors.Is(err, liftlog.ErrInvalid) {
		return 0, err
	}
	im.exercises[name] = e.ID
	return e.ID, nil
}

// run imports one workout and returns the line to print for it.
func (im *importer) run(w workout) (string, bool, error) {
	key := w.key
	found, err := call(im.s, func(token string) (liftlog.Workout, error) { return im.client.@@ll_workout_find(«token, im.me, key») })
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
	for range attempts {
		id, err := im.attempt(w, ids)
		switch {
		case err == nil:
			return fmt.Sprintf("%s: imported as %d", key, id), true, nil
		case errors.Is(err, liftlog.ErrInvalid):
			return key + ": invalid", false, nil
		case !errors.Is(err, errBroken):
			return "", false, err
		}
	}
	return key + ": failed", false, nil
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
	im := &importer{s: s, client: client, me: me, exercises: map[string]int64{}}
	ups, err := im.uploads()
	if err != nil {
		panic(err)
	}
	for _, u := range ups {
		if u.State == "committed" {
			continue
		}
		if err := im.abort(u.ID); err != nil {
			panic(err)
		}
		fmt.Fprintf(w, "aborted %d\n", u.ID)
	}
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
