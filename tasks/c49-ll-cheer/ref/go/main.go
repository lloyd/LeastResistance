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

// readAll returns every item of a paged list; fetch takes a cursor.
func readAll[T any](fetch func(cursor string) (liftlog.Page[T], error)) ([]T, error) {
	var items []T
	cursor := ""
	for {
		page, err := fetch(cursor)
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

type todo struct {
	athlete int64
	records []liftlog.Record
	private bool
}

type cheerer struct {
	client  *liftlog.Client
	token   string
	me      int64
	cheered map[int64]bool
	w       io.Writer
}

func (c *cheerer) cheer(name string, day int64) error {
	client, token := c.client, c.token
	club, err := client.@@ll_club_find(«token, name»)
	if errors.Is(err, liftlog.ErrNotFound) || errors.Is(err, liftlog.ErrInvalid) {
		fmt.Fprintf(c.w, "%s: no such club\n", name)
		return nil
	}
	if err != nil {
		return err
	}
	members, err := readAll(func(cursor string) (liftlog.Page[liftlog.Member], error) {
		return client.@@ll_club_members(«token, club.ID, cursor, 50»)
	})
	if err != nil {
		return err
	}
	var others []int64
	for _, m := range members {
		if m.Athlete != c.me {
			others = append(others, m.Athlete)
		}
	}
	if len(others) == len(members) {
		fmt.Fprintf(c.w, "%s: not a member\n", name)
		return nil
	}
	handles := map[int64]string{}
	for _, ids := range chunks(others, 50) {
		athletes, err := client.@@ll_athletes_get_many(«token, ids»)
		if err != nil {
			return err
		}
		for _, a := range athletes {
			handles[a.ID] = a.Handle
		}
	}
	var work []todo
	wanted := map[int64]bool{}
	for _, athlete := range others {
		records, err := readAll(func(cursor string) (liftlog.Page[liftlog.Record], error) {
			return client.@@ll_records_since(«token, athlete, day, cursor, 50»)
		})
		if errors.Is(err, liftlog.ErrDenied) {
			work = append(work, todo{athlete: athlete, private: true})
			continue
		}
		if err != nil {
			return err
		}
		t := todo{athlete: athlete}
		for _, r := range records {
			if !c.cheered[r.ID] {
				t.records = append(t.records, r)
				wanted[r.Exercise] = true
			}
		}
		work = append(work, t)
	}
	var exerciseIDs []int64
	for e := range wanted {
		exerciseIDs = append(exerciseIDs, e)
	}
	sort.Slice(exerciseIDs, func(i, j int) bool { return exerciseIDs[i] < exerciseIDs[j] })
	names := map[int64]string{}
	for _, ids := range chunks(exerciseIDs, 50) {
		exercises, err := client.@@ll_exercises_get_many(«token, ids»)
		if err != nil {
			return err
		}
		for _, e := range exercises {
			names[e.ID] = e.Name
		}
	}
	posted := 0
	for _, t := range work {
		if t.private {
			fmt.Fprintf(c.w, "%s private\n", handles[t.athlete])
			continue
		}
		for _, r := range t.records {
			exercise := names[r.Exercise]
			text := fmt.Sprintf("Nice %s: %s kg x %d", exercise, kg(r.Grams), r.Reps)
			if _, err := client.@@ll_comment_post(«token, "record", r.ID, text»); err != nil {
				return err
			}
			c.cheered[r.ID] = true
			posted++
			fmt.Fprintf(c.w, "%s %s %s x %d\n", handles[t.athlete], exercise, kg(r.Grams), r.Reps)
		}
	}
	fmt.Fprintf(c.w, "%s: %d new\n", name, posted)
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
	me, err := client.@@ll_whoami(«token»)
	if err != nil {
		panic(err)
	}
	mine, err := readAll(func(cursor string) (liftlog.Page[liftlog.Comment], error) {
		return client.@@ll_comments_by(«token, me, cursor, 50»)
	})
	if err != nil {
		panic(err)
	}
	c := &cheerer{client: client, token: token, me: me, cheered: map[int64]bool{}, w: w}
	for _, k := range mine {
		if k.Kind == "record" {
			c.cheered[k.Target] = true
		}
	}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) != 3 || f[0] != "cheer" {
			continue
		}
		day, _ := strconv.ParseInt(f[2], 10, 64)
		if err := c.cheer(f[1], day); err != nil {
			panic(err)
		}
	}
}
