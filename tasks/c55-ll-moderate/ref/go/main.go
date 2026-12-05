package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"sort"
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

// words returns the comment's runs of ASCII letters, lowercased.
func words(text string) []string {
	return strings.FieldsFunc(strings.ToLower(text), func(r rune) bool { return r < 'a' || r > 'z' })
}

type moderator struct {
	s      *session
	client *liftlog.Client
	me     int64
}

// post posts a club comment exactly once; count is how many the club had before.
func (m *moderator) post(club int64, text string, count int64) error {
	for {
		_, err := call(m.s, func(token string) (int64, error) { return m.client.@@ll_comment_post(«token, "club", club, text») })
		if !errors.Is(err, liftlog.ErrRetryable) {
			return err
		}
		// A lost answer still left the comment behind.
		n, err := call(m.s, func(token string) (int64, error) { return m.client.@@ll_comments_count(«token, "club", club») })
		if err != nil || n > count {
			return err
		}
	}
}

func (m *moderator) moderate(name string, banned map[string]bool) ([]string, error) {
	club, err := call(m.s, func(token string) (liftlog.Club, error) { return m.client.@@ll_club_find(«token, name») })
	if errors.Is(err, liftlog.ErrNotFound) || errors.Is(err, liftlog.ErrInvalid) {
		return []string{name + ": no such club"}, nil
	}
	if err != nil {
		return nil, err
	}
	id := club.ID
	role, err := call(m.s, func(token string) (string, error) { return m.client.@@ll_club_role(«token, id, m.me») })
	if err != nil && !errors.Is(err, liftlog.ErrNotFound) {
		return nil, err
	}
	if role != "owner" && role != "admin" {
		return []string{name + ": not a moderator"}, nil
	}
	var comments []liftlog.Comment
	cursor := ""
	for {
		page, err := call(m.s, func(token string) (liftlog.Page[liftlog.Comment], error) {
			return m.client.@@ll_comments_list(«token, "club", id, cursor, 50»)
		})
		if err != nil {
			return nil, err
		}
		comments = append(comments, page.Items...)
		if cursor = page.Next; cursor == "" {
			break
		}
	}
	var bad []liftlog.Comment
	var authors []int64
	seen := map[int64]bool{}
	for _, k := range comments {
		for _, w := range words(k.Text) {
			if banned[w] {
				bad = append(bad, k)
				if !seen[k.Author] {
					seen[k.Author] = true
					authors = append(authors, k.Author)
				}
				break
			}
		}
	}
	sort.Slice(authors, func(i, j int) bool { return authors[i] < authors[j] })
	handles := map[int64]string{}
	for i := 0; i < len(authors); i += 50 {
		ids := authors[i:min(i+50, len(authors))]
		got, err := call(m.s, func(token string) ([]liftlog.Athlete, error) { return m.client.@@ll_athletes_get_many(«token, ids») })
		if err != nil {
			return nil, err
		}
		for _, a := range got {
			handles[a.ID] = a.Handle
		}
	}
	var out []string
	strikes := map[int64]int{}
	var struck []int64
	for _, k := range bad {
		if _, err := call(m.s, func(token string) (bool, error) { return true, m.client.@@ll_comment_delete(«token, k.ID») }); err != nil {
			return nil, err
		}
		out = append(out, fmt.Sprintf("removed %d by %s", k.ID, handles[k.Author]))
		if k.Author != m.me {
			if strikes[k.Author] == 0 {
				struck = append(struck, k.Author)
			}
			strikes[k.Author]++
		}
	}
	sort.Slice(struck, func(i, j int) bool { return handles[struck[i]] < handles[struck[j]] })
	count := int64(len(comments) - len(bad))
	warned, kicked := 0, 0
	for _, a := range struck {
		h := handles[a]
		if strikes[a] == 1 {
			if err := m.post(id, "@"+h+" please keep it civil", count); err != nil {
				return nil, err
			}
			count++
			warned++
			out = append(out, "warned "+h)
			continue
		}
		_, err := call(m.s, func(token string) (bool, error) { return true, m.client.@@ll_club_kick(«token, id, a») })
		switch {
		case err == nil:
			kicked++
			out = append(out, "kicked "+h)
		case errors.Is(err, liftlog.ErrDenied):
			out = append(out, h+": may not kick")
		case errors.Is(err, liftlog.ErrNotFound):
			out = append(out, h+": already gone")
		default:
			return nil, err
		}
	}
	if len(bad) > 0 {
		if err := m.post(id, fmt.Sprintf("Moderated: %d removed", len(bad)), count); err != nil {
			return nil, err
		}
	}
	return append(out, fmt.Sprintf("%s: %d removed, %d warned, %d kicked", name, len(bad), warned, kicked)), nil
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
	m := &moderator{s: s, client: client, me: me}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) < 2 || f[0] != "moderate" {
			continue
		}
		banned := map[string]bool{}
		for _, x := range f[2:] {
			banned[x] = true
		}
		out, err := m.moderate(f[1], banned)
		if err != nil {
			panic(err)
		}
		for _, x := range out {
			fmt.Fprintln(w, x)
		}
	}
}
