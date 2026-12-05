package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/ledger"
	"lr/liftlog"
)

const (
	tag   = "booked"
	pool  = "pool"
	tries = 3
	batch = 20
	page  = 50
)

var kinds = []struct {
	err  error
	name string
}{
	{ledger.ErrInvalid, "invalid"},
	{ledger.ErrNotFound, "not_found"},
	{ledger.ErrConflict, "conflict"},
	{ledger.ErrUnbalanced, "unbalanced"},
	{ledger.ErrClosed, "closed"},
	{ledger.ErrRetryable, "retryable"},
}

func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k.err) {
			return k.name
		}
	}
	panic(err)
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

// session makes liftlog calls with a token, riding out the rate limit and expired tokens.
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

// every reads every item of a paged list.
func every(s *session, read func(token, cursor string) (liftlog.Page[liftlog.Workout], error)) ([]liftlog.Workout, error) {
	var items []liftlog.Workout
	cursor := ""
	for {
		p, err := call(s, func(token string) (liftlog.Page[liftlog.Workout], error) { return read(token, cursor) })
		if err != nil {
			return nil, err
		}
		items = append(items, p.Items...)
		if p.Next == "" {
			return items, nil
		}
		cursor = p.Next
	}
}

type syncer struct {
	site                *liftlog.Client
	books               *ledger.Client
	date                int64
	posted, found, load int64
	out                 *bufio.Writer
}

// post posts the draft and returns the sequence number and the posts made;
// a sequence number of 0 means no post committed.
func (y *syncer) post(draft int64, key string) (int64, int, error) {
	for n := 1; n <= tries; n++ {
		seq, err := y.books.@@lg_post(«draft, key, y.date»)
		if err == nil {
			return seq, n, nil
		}
		if !errors.Is(err, ledger.ErrRetryable) {
			return 0, n, err
		}
	}
	// A retryable failure may hide a commit, and only the key can tell.
	seq, err := y.books.@@lg_entry_by_key(«key»)
	if errors.Is(err, ledger.ErrNotFound) {
		return 0, tries, nil
	}
	return must(seq, err), tries, nil
}

func (y *syncer) postLoad(s *session, account string, w liftlog.Workout, load int64) string {
	key := "train:" + s.handle + ":" + w.Key
	memo := "w" + strconv.FormatInt(w.ID, 10)
	draft := must(y.books.@@lg_new_draft(«memo»))
	neg := -load
	err := y.books.@@lg_draft_add(«draft, account, load»)
	if err == nil {
		err = y.books.@@lg_draft_add(«draft, pool, neg»)
	}
	var seq int64
	var n int
	if err == nil {
		seq, n, err = y.post(draft, key)
	}
	if err != nil || seq == 0 {
		must(0, y.books.@@lg_draft_discard(«draft»))
		if err != nil {
			return kind(err)
		}
		return "gave up"
	}
	must(call(s, func(token string) (bool, error) { return true, y.site.@@ll_workout_tag(«token, w.ID, tag») }))
	y.posted++
	y.load += load
	return fmt.Sprintf("posted %d tries %d", seq, n)
}

func (y *syncer) athlete(handle, password string, first, last int64) {
	s := &session{client: y.site, handle: handle, password: password}
	var err error
	if s.token, err = y.site.@@ll_login(«handle, password»); err != nil {
		if !errors.Is(err, liftlog.ErrDenied) {
			panic(err)
		}
		fmt.Fprintf(y.out, "%s: login denied\n", handle)
		return
	}
	account := "load:" + handle
	exists, err := y.books.@@lg_account_exists(«account»)
	if err == nil && !exists {
		if err = y.books.@@lg_open_account(«account, "expense", "KGR"»); err == nil {
			fmt.Fprintf(y.out, "%s: opened %s\n", handle, account)
		}
	}
	if err != nil {
		fmt.Fprintf(y.out, "%s: %s\n", handle, kind(err))
		return
	}
	me := must(call(s, func(token string) (int64, error) { return y.site.@@ll_whoami(«token») }))
	listed, err := every(s, func(token, cursor string) (liftlog.Page[liftlog.Workout], error) {
		return y.site.@@ll_workouts_list(«token, me, first, last, cursor, page»)
	})
	if errors.Is(err, liftlog.ErrInvalid) {
		fmt.Fprintf(y.out, "%s: invalid\n", handle)
		return
	}
	must(0, err)
	var workouts []liftlog.Workout
	for _, w := range listed {
		if w.Key != "" {
			workouts = append(workouts, w)
		}
	}
	if len(workouts) == 0 {
		return
	}
	booked := map[int64]bool{}
	tagged := must(every(s, func(token, cursor string) (liftlog.Page[liftlog.Workout], error) {
		return y.site.@@ll_workouts_tagged(«token, me, tag, cursor, page»)
	}))
	for _, w := range tagged {
		booked[w.ID] = true
	}
	result := map[int64]string{}
	var todo []liftlog.Workout
	for _, w := range workouts {
		if booked[w.ID] {
			result[w.ID] = "booked"
			continue
		}
		key := "train:" + handle + ":" + w.Key
		seq, err := y.books.@@lg_entry_by_key(«key»)
		switch {
		case errors.Is(err, ledger.ErrInvalid):
			result[w.ID] = "invalid"
		case errors.Is(err, ledger.ErrNotFound):
			todo = append(todo, w)
		default:
			must(seq, err)
			must(call(s, func(token string) (bool, error) { return true, y.site.@@ll_workout_tag(«token, w.ID, tag») }))
			result[w.ID] = fmt.Sprintf("found %d", seq)
			y.found++
		}
	}
	volume := map[int64]int64{}
	var ids []int64
	for _, w := range todo {
		if w.Sets > 0 {
			ids = append(ids, w.ID)
		}
	}
	for i := 0; i < len(ids); i += batch {
		chunk := ids[i:min(i+batch, len(ids))]
		sets := must(call(s, func(token string) ([]liftlog.Set, error) { return y.site.@@ll_sets_for_workouts(«token, chunk») }))
		for _, st := range sets {
			volume[st.Workout] += st.Grams * st.Reps
		}
	}
	for _, w := range todo {
		if load := volume[w.ID] / 1000; load > 0 {
			result[w.ID] = y.postLoad(s, account, w, load)
		} else {
			result[w.ID] = "no load"
		}
	}
	for _, w := range workouts {
		fmt.Fprintf(y.out, "%s %s: %s\n", handle, w.Key, result[w.ID])
	}
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var lines [][]string
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			lines = append(lines, f)
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	date, _ := strconv.ParseInt(lines[0][1], 10, 64)
	y := &syncer{site: liftlog.Connect(), books: ledger.Connect(), date: date, out: out}
	for _, f := range lines[1:] {
		first, _ := strconv.ParseInt(f[3], 10, 64)
		last, _ := strconv.ParseInt(f[4], 10, 64)
		y.athlete(f[1], f[2], first, last)
	}
	fmt.Fprintf(out, "posted %d found %d load %d\n", y.posted, y.found, y.load)
}
