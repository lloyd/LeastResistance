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
	"lr/parcelpost"
)

const (
	tries   = 3
	postage = "postage"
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
	{parcelpost.ErrInvalid, "invalid"},
	{parcelpost.ErrNotFound, "not_found"},
	{parcelpost.ErrConflict, "conflict"},
	{parcelpost.ErrDenied, "denied"},
	{parcelpost.ErrBadAddress, "bad_address"},
	{parcelpost.ErrUnavailable, "unavailable"},
	{parcelpost.ErrExpired, "expired"},
	{parcelpost.ErrInsufficient, "insufficient"},
	{parcelpost.ErrRetryable, "retryable"},
	{parcelpost.ErrIllegal, "illegal"},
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

type shipper struct {
	post          *parcelpost.Client
	books         *ledger.Client
	account       string
	date          int64
	shipped, cost int64
}

// buy buys a label for the parcel, or returns the failure that ends trying.
func (s *shipper) buy(parcel, carrier, service string) (string, error) {
	quote, err := s.post.@@pp_get_quote(«parcel, carrier, service»)
	if err != nil {
		return "", err
	}
	failed := 0
	for {
		label, err := s.post.@@pp_buy_label(«quote»)
		switch {
		case err == nil:
			return label, nil
		case errors.Is(err, parcelpost.ErrRetryable):
			failed++
			if failed == tries {
				return "", err
			}
		case errors.Is(err, parcelpost.ErrExpired):
			if quote, err = s.post.@@pp_get_quote(«parcel, carrier, service»); err != nil {
				return "", err
			}
		default:
			return "", err
		}
	}
}

// charge posts the draft and returns the entry's sequence number, or 0 if no
// post committed.
func (s *shipper) charge(draft int64, key string) (int64, error) {
	for n := 0; n < tries; n++ {
		seq, err := s.books.@@lg_post(«draft, key, s.date»)
		if !errors.Is(err, ledger.ErrRetryable) {
			return seq, err
		}
	}
	// A retryable failure may hide a commit, and only the key can tell.
	seq, err := s.books.@@lg_entry_by_key(«key»)
	if errors.Is(err, ledger.ErrNotFound) {
		return 0, nil
	}
	return must(seq, err), nil
}

func (s *shipper) void(label string) {
	for {
		_, err := s.post.@@pp_void_label(«label»)
		if !errors.Is(err, parcelpost.ErrRetryable) {
			must(0, err)
			return
		}
	}
}

func (s *shipper) order(oid, src, dst string, dims [4]int64, carrier, service string) string {
	key := "ship:" + oid
	seq, err := s.books.@@lg_entry_by_key(«key»)
	if err == nil {
		return fmt.Sprintf("booked %d", seq)
	}
	if !errors.Is(err, ledger.ErrNotFound) {
		return kind(err)
	}
	weight, length, width, height := dims[0], dims[1], dims[2], dims[3]
	parcel, err := s.post.@@pp_create_parcel(«s.account, weight, length, width, height»)
	if err != nil {
		return kind(err)
	}
	var label string
	err = s.post.@@pp_set_route(«parcel, src, dst»)
	if err == nil {
		label, err = s.buy(parcel, carrier, service)
	}
	if err != nil {
		must(0, s.post.@@pp_cancel_parcel(«parcel»))
		return kind(err)
	}
	price := must(s.post.@@pp_label_price(«label»))
	draft := must(s.books.@@lg_new_draft(«"ship"»))
	expense := "shipping:" + carrier
	neg := -price
	err = s.books.@@lg_draft_add(«draft, expense, price»)
	if err == nil {
		err = s.books.@@lg_draft_add(«draft, postage, neg»)
	}
	seq = 0
	if err == nil {
		seq, err = s.charge(draft, key)
	}
	if err != nil || seq == 0 {
		must(0, s.books.@@lg_draft_discard(«draft»))
		s.void(label)
		must(0, s.post.@@pp_cancel_parcel(«parcel»))
		why := "retryable"
		if err != nil {
			why = kind(err)
		}
		return "voided " + why
	}
	s.shipped++
	s.cost += price
	return fmt.Sprintf("shipped %s %s %d as %d", parcel, label, price, seq)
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
	date, _ := strconv.ParseInt(lines[1][1], 10, 64)
	s := &shipper{post: parcelpost.Connect(), books: ledger.Connect(), account: lines[0][1], date: date}
	for _, f := range lines[2:] {
		var dims [4]int64
		for i := range dims {
			dims[i], _ = strconv.ParseInt(f[4+i], 10, 64)
		}
		fmt.Fprintf(out, "%s: %s\n", f[1], s.order(f[1], f[2], f[3], dims, f[8], f[9]))
	}
	balance := ""
	if b, err := s.post.@@pp_balance(«s.account»); err != nil {
		balance = kind(err)
	} else {
		balance = strconv.FormatInt(b, 10)
	}
	fmt.Fprintf(out, "shipped %d cost %d balance %s\n", s.shipped, s.cost, balance)
}
