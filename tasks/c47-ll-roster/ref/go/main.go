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

var rank = map[string]int{"owner": 0, "admin": 1, "member": 2}

type row struct {
	handle string
	member liftlog.Member
}

func roster(client *liftlog.Client, token, name string, w io.Writer) error {
	club, err := client.@@ll_club_find(«token, name»)
	if errors.Is(err, liftlog.ErrNotFound) || errors.Is(err, liftlog.ErrInvalid) {
		fmt.Fprintf(w, "%s: no such club\n", name)
		return nil
	}
	if err != nil {
		return err
	}
	var rows []row
	cursor := ""
	for {
		page, err := client.@@ll_club_members(«token, club.ID, cursor, 50»)
		if err != nil {
			return err
		}
		ids := make([]int64, len(page.Items))
		for i, m := range page.Items {
			ids[i] = m.Athlete
		}
		athletes, err := client.@@ll_athletes_get_many(«token, ids»)
		if err != nil {
			return err
		}
		handles := map[int64]string{}
		for _, a := range athletes {
			handles[a.ID] = a.Handle
		}
		for _, m := range page.Items {
			rows = append(rows, row{handles[m.Athlete], m})
		}
		cursor = page.Next
		if cursor == "" {
			break
		}
	}
	sort.Slice(rows, func(i, j int) bool {
		a, b := rows[i], rows[j]
		if rank[a.member.Role] != rank[b.member.Role] {
			return rank[a.member.Role] < rank[b.member.Role]
		}
		return a.handle < b.handle
	})
	fmt.Fprintf(w, "%s: %d\n", name, len(rows))
	for _, r := range rows {
		fmt.Fprintf(w, "%s %s %d\n", r.member.Role, r.handle, r.member.Since)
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
		if len(f) != 2 || f[0] != "club" {
			continue
		}
		if err := roster(client, token, f[1], w); err != nil {
			panic(err)
		}
	}
}
