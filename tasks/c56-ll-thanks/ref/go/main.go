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

func pages[T any](s *session, fetch func(token, cursor string) (liftlog.Page[T], error)) ([]T, error) {
	var items []T
	cursor := ""
	for {
		page, err := call(s, func(token string) (liftlog.Page[T], error) { return fetch(token, cursor) })
		if err != nil {
			return nil, err
		}
		items = append(items, page.Items...)
		if cursor = page.Next; cursor == "" {
			return items, nil
		}
	}
}

type thanker struct {
	s      *session
	client *liftlog.Client
	me     int64
}

func (th *thanker) comments(workout int64) ([]liftlog.Comment, error) {
	return pages(th.s, func(token, cursor string) (liftlog.Page[liftlog.Comment], error) {
		return th.client.@@ll_comments_list(«token, "workout", workout, cursor, 50»)
	})
}

// reply posts a reply exactly once and returns its id.
func (th *thanker) reply(workout int64, text string) (int64, error) {
	for {
		id, err := call(th.s, func(token string) (int64, error) {
			return th.client.@@ll_comment_post(«token, "workout", workout, text»)
		})
		if !errors.Is(err, liftlog.ErrRetryable) {
			return id, err
		}
		// A lost answer still left the reply behind.
		ks, err := th.comments(workout)
		if err != nil {
			return 0, err
		}
		for _, k := range ks {
			if k.Author == th.me && k.Text == text {
				return k.ID, nil
			}
		}
	}
}

func (th *thanker) thank(first, last int64) ([]string, error) {
	head := fmt.Sprintf("thank %d %d", first, last)
	workouts, err := pages(th.s, func(token, cursor string) (liftlog.Page[liftlog.Workout], error) {
		return th.client.@@ll_workouts_list(«token, th.me, first, last, cursor, 50»)
	})
	if errors.Is(err, liftlog.ErrInvalid) {
		return []string{head + ": bad range"}, nil
	}
	if err != nil {
		return nil, err
	}
	threads := make([][]liftlog.Comment, len(workouts))
	var authors []int64
	seen := map[int64]bool{}
	for i, w := range workouts {
		if threads[i], err = th.comments(w.ID); err != nil {
			return nil, err
		}
		for _, k := range threads[i] {
			if k.Author != th.me && !seen[k.Author] {
				seen[k.Author] = true
				authors = append(authors, k.Author)
			}
		}
	}
	sort.Slice(authors, func(i, j int) bool { return authors[i] < authors[j] })
	handles := map[int64]string{}
	for i := 0; i < len(authors); i += 50 {
		ids := authors[i:min(i+50, len(authors))]
		got, err := call(th.s, func(token string) ([]liftlog.Athlete, error) { return th.client.@@ll_athletes_get_many(«token, ids») })
		if err != nil {
			return nil, err
		}
		for _, a := range got {
			handles[a.ID] = a.Handle
		}
	}
	var out []string
	replied, removed := 0, 0
	for i, w := range workouts {
		want := map[string]int64{}
		var order []string
		for _, k := range threads[i] {
			if k.Author != th.me {
				text := fmt.Sprintf("thanks @%s re #%d", handles[k.Author], k.ID)
				want[text] = k.ID
				order = append(order, text)
			}
		}
		kept := map[string]bool{}
		for _, k := range threads[i] {
			if k.Author != th.me || !strings.HasPrefix(k.Text, "thanks @") {
				continue
			}
			if _, ok := want[k.Text]; ok && !kept[k.Text] {
				kept[k.Text] = true
				continue
			}
			if _, err := call(th.s, func(token string) (bool, error) { return true, th.client.@@ll_comment_delete(«token, k.ID») }); err != nil {
				return nil, err
			}
			removed++
			out = append(out, fmt.Sprintf("removed %d", k.ID))
		}
		for _, text := range order {
			if kept[text] {
				continue
			}
			id, err := th.reply(w.ID, text)
			if err != nil {
				return nil, err
			}
			replied++
			out = append(out, fmt.Sprintf("reply %d to %d", id, want[text]))
		}
	}
	return append(out, fmt.Sprintf("%s: %d replied, %d removed", head, replied, removed)), nil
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
	th := &thanker{s: s, client: client, me: me}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) != 3 || f[0] != "thank" {
			continue
		}
		first, _ := strconv.ParseInt(f[1], 10, 64)
		last, _ := strconv.ParseInt(f[2], 10, 64)
		out, err := th.thank(first, last)
		if err != nil {
			panic(err)
		}
		for _, x := range out {
			fmt.Fprintln(w, x)
		}
	}
}
