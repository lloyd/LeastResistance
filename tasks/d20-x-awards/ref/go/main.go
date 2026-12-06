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

	"lr/docweave"
	"lr/liftlog"
	"lr/parcelpost"
)

const (
	pageSize = 50
	batch    = 50
	tries    = 3
)

// errDear gives up a medal whose quote is over the budget.
var errDear = errors.New("dear")

var kinds = []error{
	errDear,
	liftlog.ErrInvalid, liftlog.ErrNotFound, liftlog.ErrConflict, liftlog.ErrDenied, liftlog.ErrUnauthorized,
	liftlog.ErrExpired, liftlog.ErrRateLimited, liftlog.ErrRetryable, liftlog.ErrFailed,
	docweave.ErrInvalid, docweave.ErrNotFound, docweave.ErrConflict, docweave.ErrNesting, docweave.ErrBroken,
	docweave.ErrBusy,
	parcelpost.ErrInvalid, parcelpost.ErrNotFound, parcelpost.ErrConflict, parcelpost.ErrDenied,
	parcelpost.ErrBadAddress, parcelpost.ErrUnavailable, parcelpost.ErrExpired, parcelpost.ErrInsufficient,
	parcelpost.ErrRetryable, parcelpost.ErrIllegal,
}

// kind names a failure by the sentinel it wraps, whose text is the kind.
func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k) {
			return k.Error()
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

func check(err error) {
	if err != nil {
		panic(err)
	}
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

// every reads every item of a paged list, or the failure that stopped it.
func every[T any](s *session, read func(token, cursor string) (liftlog.Page[T], error)) ([]T, error) {
	var items []T
	cursor := ""
	for {
		p, err := call(s, func(token string) (liftlog.Page[T], error) { return read(token, cursor) })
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

// entry is a ranked contender with the record they are ranked by.
type entry struct {
	athlete liftlog.Athlete
	record  liftlog.Record
}

type awards struct {
	site                            *liftlog.Client
	docs                            *docweave.Client
	post                            *parcelpost.Client
	s                               *session
	cfg                             map[string][]string
	addresses                       map[string]string
	lift, prefix                    string
	account, origin, carrier, service string
	since, budget, places           int64
	medal                           []int64
	me, exercise                    int64
	contenders                      []liftlog.Athlete
	shipped, postage, noted         int64
}

func number(text string) int64 {
	n, _ := strconv.ParseInt(text, 10, 64)
	return n
}

// setup logs in and finds the club, the lift and the contenders; it returns
// the line to print when one of them fails, else "".
func (a *awards) setup() string {
	handle, password := a.cfg["coach"][0], a.cfg["coach"][1]
	token, err := a.site.@@ll_login(«handle, password»)
	if err != nil {
		return "coach: " + kind(err)
	}
	a.s = &session{client: a.site, handle: handle, password: password, token: token}
	site := a.site
	a.me = must(call(a.s, func(token string) (int64, error) { return site.@@ll_whoami(«token») }))
	clubName := a.cfg["club"][0]
	club, err := call(a.s, func(token string) (liftlog.Club, error) { return site.@@ll_club_find(«token, clubName») })
	if err != nil {
		return "club: " + kind(err)
	}
	exercise, err := call(a.s, func(token string) (liftlog.Exercise, error) { return site.@@ll_exercise_find(«token, a.lift») })
	if err != nil {
		return "lift: " + kind(err)
	}
	a.exercise = exercise.ID
	members := must(every(a.s, func(token, cursor string) (liftlog.Page[liftlog.Member], error) {
		return site.@@ll_club_members(«token, club.ID, cursor, pageSize»)
	}))
	var ids []int64
	for _, m := range members {
		if m.Athlete != a.me {
			ids = append(ids, m.Athlete)
		}
	}
	for i := 0; i < len(ids); i += batch {
		chunk := ids[i:min(i+batch, len(ids))]
		got := must(call(a.s, func(token string) ([]liftlog.Athlete, error) { return site.@@ll_athletes_get_many(«token, chunk») }))
		a.contenders = append(a.contenders, got...)
	}
	return ""
}

// ranking returns the ranked contenders, best first, and how many were hidden.
func (a *awards) ranking() ([]entry, int) {
	site := a.site
	var ranked []entry
	hidden := 0
	for _, who := range a.contenders {
		id := who.ID
		records, err := every(a.s, func(token, cursor string) (liftlog.Page[liftlog.Record], error) {
			return site.@@ll_records_since(«token, id, a.since, cursor, pageSize»)
		})
		if errors.Is(err, liftlog.ErrDenied) {
			hidden++
			continue
		}
		check(err)
		for _, r := range records {
			if r.Exercise == a.exercise {
				ranked = append(ranked, entry{who, r})
			}
		}
	}
	sort.SliceStable(ranked, func(i, j int) bool {
		x, y := ranked[i], ranked[j]
		if x.record.Grams != y.record.Grams {
			return x.record.Grams > y.record.Grams
		}
		if x.record.Day != y.record.Day {
			return x.record.Day < y.record.Day
		}
		return x.athlete.ID < y.athlete.ID
	})
	return ranked, hidden
}

// fill adds the certificate's nodes to a builder.
func fill(b *docweave.Builder, handle string, place, grams int64) error {
	placeText, gramsText := strconv.FormatInt(place, 10), strconv.FormatInt(grams, 10)
	title := "Place " + placeText
	text := fmt.Sprintf("%s lifted %d g", handle, grams)
	if err := b.@@dw_attr(«"who", handle»); err != nil {
		return err
	}
	if err := b.@@dw_attr(«"place", placeText»); err != nil {
		return err
	}
	if err := b.@@dw_attr(«"grams", gramsText»); err != nil {
		return err
	}
	if err := b.@@dw_open_section(«title»); err != nil {
		return err
	}
	if err := b.@@dw_para(«text»); err != nil {
		return err
	}
	return b.@@dw_close_section()
}

// certificate builds and commits the certificate; it returns the failure that ends it.
func (a *awards) certificate(doc, handle string, place, grams int64) error {
	for build := 1; ; build++ {
		b, err := a.docs.@@dw_begin(«doc»)
		if err != nil {
			return err
		}
		if err := fill(b, handle, place, grams); err != nil {
			check(b.@@dw_abandon())
			if errors.Is(err, docweave.ErrBroken) && build < tries {
				continue
			}
			return err
		}
		for attempt := 1; ; attempt++ {
			_, err := b.@@dw_commit()
			if err == nil {
				return nil
			}
			if !errors.Is(err, docweave.ErrBusy) || attempt == tries {
				check(b.@@dw_abandon())
				return err
			}
		}
	}
}

// buy quotes and buys the parcel's label; it returns the label and its price.
func (a *awards) buy(parcel string) (string, int64, error) {
	post := a.post
	quote, err := post.@@pp_get_quote(«parcel, a.carrier, a.service»)
	if err != nil {
		return "", 0, err
	}
	price := must(post.@@pp_quote_price(«quote»))
	if price > a.budget {
		return "", 0, errDear
	}
	failed := 0
	for {
		label, err := post.@@pp_buy_label(«quote»)
		switch {
		case err == nil:
			return label, price, nil
		case errors.Is(err, parcelpost.ErrRetryable):
			failed++
			if failed == tries {
				return "", 0, err
			}
		case errors.Is(err, parcelpost.ErrExpired):
			if quote, err = post.@@pp_get_quote(«parcel, a.carrier, a.service»); err != nil {
				return "", 0, err
			}
		default:
			return "", 0, err
		}
	}
}

func (a *awards) tracking(label string) string {
	return must(a.post.@@pp_label_tracking(«label»))
}

func (a *awards) journal(doc string, root int64, key, value string) {
	check(a.docs.@@dw_set_attr(«doc, root, key, value»))
}

// ship returns the medal's part of the winner's line.
func (a *awards) ship(doc string, root int64, notes map[string]string, handle string) string {
	post := a.post
	if n, ok := notes["label"]; ok {
		return "sent " + a.tracking("L"+n)
	}
	to, ok := a.addresses[handle]
	if !ok {
		return "noaddress"
	}
	parcel := ""
	if n, ok := notes["parcel"]; ok {
		parcel = "P" + n
		status, err := post.@@pp_parcel_status(«parcel»)
		if errors.Is(err, parcelpost.ErrNotFound) {
			status = "cancelled"
		} else {
			check(err)
		}
		switch status {
		case "cancelled":
			parcel = ""
		case "created":
		default:
			// The label was bought, but the run stopped before journaling it.
			label := must(post.@@pp_parcel_label(«parcel»))
			a.journal(doc, root, "label", label[1:])
			a.shipped++
			return "shipped " + a.tracking(label)
		}
	}
	if parcel == "" {
		var err error
		parcel, err = post.@@pp_create_parcel(«a.account, a.medal[0], a.medal[1], a.medal[2], a.medal[3]»)
		if err != nil {
			return "unshipped " + kind(err)
		}
		a.journal(doc, root, "parcel", parcel[1:])
	}
	var label string
	var price int64
	err := post.@@pp_set_route(«parcel, a.origin, to»)
	if err == nil {
		label, price, err = a.buy(parcel)
	}
	if err != nil {
		check(post.@@pp_cancel_parcel(«parcel»))
		check(a.docs.@@dw_del_attr(«doc, root, "parcel"»))
		return "unshipped " + kind(err)
	}
	a.journal(doc, root, "label", label[1:])
	a.shipped++
	a.postage += price
	return "shipped " + a.tracking(label)
}

// posted returns the id of a comment of yours with the text on the record, or 0.
func (a *awards) posted(record int64, text string) (int64, error) {
	site := a.site
	comments, err := every(a.s, func(token, cursor string) (liftlog.Page[liftlog.Comment], error) {
		return site.@@ll_comments_list(«token, "record", record, cursor, pageSize»)
	})
	for _, c := range comments {
		if c.Author == a.me && c.Text == text {
			return c.ID, nil
		}
	}
	return 0, err
}

// noteOnce posts the comment unless it is there already; it returns its id.
func (a *awards) noteOnce(record int64, text string) (int64, error) {
	site := a.site
	id, err := a.posted(record, text)
	for posts := 1; id == 0 && err == nil; posts++ {
		id, err = call(a.s, func(token string) (int64, error) {
			return site.@@ll_comment_post(«token, "record", record, text»)
		})
		if !errors.Is(err, liftlog.ErrRetryable) {
			break
		}
		// A lost answer may hide a comment that was posted after all.
		found, ferr := a.posted(record, text)
		switch {
		case ferr != nil:
			id, err = 0, ferr
		case found != 0:
			id, err = found, nil
		case posts < tries:
			err = nil
		}
	}
	return id, err
}

// comment returns the comment's part of the winner's line.
func (a *awards) comment(doc string, root int64, notes map[string]string, record int64, text string) string {
	if n, ok := notes["comment"]; ok {
		return "comment " + n
	}
	id, err := a.noteOnce(record, text)
	if err != nil {
		return "uncommented " + kind(err)
	}
	a.journal(doc, root, "comment", strconv.FormatInt(id, 10))
	a.noted++
	return fmt.Sprintf("comment %d", id)
}

func (a *awards) winner(place int64, e entry) string {
	docs := a.docs
	handle, grams := e.athlete.Handle, e.record.Grams
	doc := a.prefix + strconv.FormatInt(e.athlete.ID, 10)
	head := fmt.Sprintf("%s: place %d %d g doc %s", handle, place, grams, doc)
	exists, err := docs.@@dw_exists(«doc»)
	made := "kept"
	if err == nil && !exists {
		err = a.certificate(doc, handle, place, grams)
		made = "made"
	}
	if err != nil {
		return head + " " + kind(err)
	}
	root := must(docs.@@dw_root(«doc»))
	notes := map[string]string{}
	for _, kv := range must(docs.@@dw_attrs(«doc, root»)) {
		notes[kv.Key] = kv.Value
	}
	if notes["who"] != handle {
		return head + " taken"
	}
	sent := a.ship(doc, root, notes, handle)
	text := fmt.Sprintf("Place %d in %s: %d g", place, a.lift, grams)
	note := a.comment(doc, root, notes, e.record.ID, text)
	return fmt.Sprintf("%s %s %s %s", head, made, sent, note)
}

func (a *awards) run(out *bufio.Writer) {
	if failed := a.setup(); failed != "" {
		fmt.Fprintln(out, failed)
		return
	}
	ranked, hidden := a.ranking()
	fmt.Fprintf(out, "ranked %d hidden %d\n", len(ranked), hidden)
	winners := ranked[:min(int64(len(ranked)), a.places)]
	for i, e := range winners {
		fmt.Fprintln(out, a.winner(int64(i+1), e))
	}
	balance := ""
	if b, err := a.post.@@pp_balance(«a.account»); err != nil {
		balance = kind(err)
	} else {
		balance = strconv.FormatInt(b, 10)
	}
	fmt.Fprintf(out, "awarded %d shipped %d postage %d noted %d balance %s\n", len(winners), a.shipped, a.postage,
		a.noted, balance)
}

func main() {
	text, err := io.ReadAll(os.Stdin)
	check(err)
	cfg, addresses := map[string][]string{}, map[string]string{}
	for _, line := range strings.Split(string(text), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 0:
		case f[0] == "address":
			if _, ok := addresses[f[1]]; !ok {
				addresses[f[1]] = f[2]
			}
		default:
			cfg[f[0]] = f[1:]
		}
	}
	a := &awards{site: liftlog.Connect(), docs: docweave.Connect(), post: parcelpost.Connect(), cfg: cfg,
		addresses: addresses, lift: cfg["lift"][0], since: number(cfg["since"][0]), prefix: cfg["prefix"][0],
		account: cfg["post"][0], origin: cfg["post"][1], carrier: cfg["post"][2], service: cfg["post"][3],
		budget: number(cfg["budget"][0]), places: number(cfg["winners"][0])}
	for _, x := range cfg["medal"] {
		a.medal = append(a.medal, number(x))
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	a.run(out)
}
