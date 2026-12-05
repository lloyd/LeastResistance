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

// script runs club commands as whoever logged in last.
type script struct {
	client *liftlog.Client
	token  string
	live   bool
	me     int64
	ids    map[string]int64
}

func (s *script) login(handle, password string) ([]string, error) {
	token, err := s.client.@@ll_login(«handle, password»)
	if errors.Is(err, liftlog.ErrDenied) {
		s.live = false
		return []string{handle + ": login denied"}, nil
	}
	if err != nil {
		return nil, err
	}
	s.token, s.live = token, true
	s.me, err = s.client.@@ll_whoami(«token»)
	return nil, err
}

// athlete returns the athlete's id, or 0 if no athlete has the handle.
func (s *script) athlete(handle string) (int64, error) {
	if id, ok := s.ids[handle]; ok {
		return id, nil
	}
	a, err := s.client.@@ll_athlete_find(«s.token, handle»)
	if err != nil && !errors.Is(err, liftlog.ErrNotFound) && !errors.Is(err, liftlog.ErrInvalid) {
		return 0, err
	}
	s.ids[handle] = a.ID
	return a.ID, nil
}

type reply struct {
	kind error
	msg  string
}

// outcome maps how a call ended to its message: done on success, else the
// message for its kind of failure.
func outcome(err error, done string, replies ...reply) (string, error) {
	if err == nil {
		return done, nil
	}
	for _, r := range replies {
		if errors.Is(err, r.kind) {
			return r.msg, nil
		}
	}
	return "", err
}

func (s *script) run(cmd, name string, args []string) ([]string, error) {
	if !s.live {
		return []string{name + ": no session"}, nil
	}
	club, err := s.client.@@ll_club_find(«s.token, name»)
	if errors.Is(err, liftlog.ErrNotFound) || errors.Is(err, liftlog.ErrInvalid) {
		return []string{name + ": no such club"}, nil
	}
	if err != nil {
		return nil, err
	}
	var lines []string
	switch cmd {
	case "invite":
		lines, err = s.invite(club, args)
	case "staff":
		lines, err = s.staff(club, args)
	default:
		var line string
		line, err = s.single(cmd, club, args)
		lines = []string{line}
	}
	for i := range lines {
		lines[i] = name + ": " + lines[i]
	}
	return lines, err
}

func (s *script) single(cmd string, club liftlog.Club, args []string) (string, error) {
	switch cmd {
	case "join":
		err := s.client.@@ll_club_join(«s.token, club.ID»)
		return outcome(err, "joined", reply{liftlog.ErrDenied, "not invited"}, reply{liftlog.ErrConflict, "already a member"})
	case "leave":
		err := s.client.@@ll_club_leave(«s.token, club.ID»)
		return outcome(err, "left", reply{liftlog.ErrNotFound, "not a member"}, reply{liftlog.ErrConflict, "owner cannot leave"})
	}
	who := args[0]
	a, err := s.athlete(who)
	if err != nil || a == 0 {
		return who + " unknown", err
	}
	if cmd == "kick" {
		err := s.client.@@ll_club_kick(«s.token, club.ID, a»)
		return outcome(err, "removed "+who, reply{liftlog.ErrNotFound, who + " not a member"},
			reply{liftlog.ErrDenied, "may not remove " + who}, reply{liftlog.ErrConflict, who + " is the owner"})
	}
	err = s.client.@@ll_club_transfer(«s.token, club.ID, a»)
	return outcome(err, "handed to "+who, reply{liftlog.ErrNotFound, who + " not a member"},
		reply{liftlog.ErrDenied, "not the owner"}, reply{liftlog.ErrConflict, "already yours"})
}

func (s *script) invite(club liftlog.Club, handles []string) ([]string, error) {
	role, err := s.client.@@ll_club_role(«s.token, club.ID, s.me»)
	if err != nil && !errors.Is(err, liftlog.ErrNotFound) {
		return nil, err
	}
	if role != "owner" && role != "admin" {
		return []string{"not an admin"}, nil
	}
	var out []string
	for _, who := range handles {
		a, err := s.athlete(who)
		if err != nil {
			return nil, err
		}
		if a == 0 {
			out = append(out, who+" unknown")
			continue
		}
		err = s.client.@@ll_club_invite(«s.token, club.ID, a»)
		line, err := outcome(err, "invited "+who, reply{liftlog.ErrConflict, who + " already in"})
		if err != nil {
			return nil, err
		}
		out = append(out, line)
	}
	return out, nil
}

func (s *script) staff(club liftlog.Club, handles []string) ([]string, error) {
	if club.Owner != s.me {
		return []string{"not the owner"}, nil
	}
	roles := map[int64]string{}
	cursor := ""
	for {
		page, err := s.client.@@ll_club_members(«s.token, club.ID, cursor, 50»)
		if err != nil {
			return nil, err
		}
		for _, m := range page.Items {
			roles[m.Athlete] = m.Role
		}
		if cursor = page.Next; cursor == "" {
			break
		}
	}
	var out []string
	wanted := map[int64]bool{}
	for _, who := range handles {
		a, err := s.athlete(who)
		if err != nil {
			return nil, err
		}
		switch {
		case a == 0:
			out = append(out, who+" unknown")
		case a == s.me:
			out = append(out, who+" is the owner")
		case roles[a] == "":
			out = append(out, who+" not a member")
		default:
			wanted[a] = true
			if roles[a] == "member" {
				if err := s.client.@@ll_club_set_role(«s.token, club.ID, a, "admin"»); err != nil {
					return nil, err
				}
				roles[a] = "admin"
				out = append(out, "promoted "+who)
			}
		}
	}
	var drop []int64
	for a, r := range roles {
		if r == "admin" && !wanted[a] {
			drop = append(drop, a)
		}
	}
	sort.Slice(drop, func(i, j int) bool { return drop[i] < drop[j] })
	handleOf := map[int64]string{}
	for i := 0; i < len(drop); i += 50 {
		ids := drop[i:min(i+50, len(drop))]
		got, err := s.client.@@ll_athletes_get_many(«s.token, ids»)
		if err != nil {
			return nil, err
		}
		for _, x := range got {
			handleOf[x.ID] = x.Handle
		}
	}
	sort.Slice(drop, func(i, j int) bool { return handleOf[drop[i]] < handleOf[drop[j]] })
	for _, a := range drop {
		if err := s.client.@@ll_club_set_role(«s.token, club.ID, a, "member"»); err != nil {
			return nil, err
		}
		roles[a] = "member"
		out = append(out, "demoted "+handleOf[a])
	}
	admins := 0
	for _, r := range roles {
		if r == "admin" {
			admins++
		}
	}
	return append(out, fmt.Sprintf("%d admins", admins)), nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	s := &script{client: liftlog.Connect(), ids: map[string]int64{}}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) < 2 {
			continue
		}
		var out []string
		var err error
		if f[0] == "login" {
			out, err = s.login(f[1], f[2])
		} else {
			out, err = s.run(f[0], f[1], f[2:])
		}
		if err != nil {
			panic(err)
		}
		for _, x := range out {
			fmt.Fprintln(w, x)
		}
	}
}
