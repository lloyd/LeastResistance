// Command ledger replays account commands from stdin. Money is integer cents throughout.
package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

const (
	capCents       = 10_000_000_000
	maxSplit       = 10
	maxBasisPoints = 1000
	basisPerWhole  = 10000
	baseCurrency   = "USD"
	// Rates are kept in millionths of a USD per unit.
	rateOne = 1_000_000
	minRate = 10_000
	maxRate = 100_000_000
)

var (
	nameRe   = regexp.MustCompile(`^[a-z][a-z0-9_]{0,15}$`)
	amountRe = regexp.MustCompile(`^(0|[1-9][0-9]{0,8})(?:\.([0-9]{2}))?$`)
	countRe  = regexp.MustCompile(`^[1-9][0-9]{0,8}$`)
	basisRe  = regexp.MustCompile(`^(0|-?[1-9][0-9]{0,3})$`)
	currRe   = regexp.MustCompile(`^[A-Z]{3}$`)
	rateRe   = regexp.MustCompile(`^(0|[1-9][0-9]{0,2})(?:\.([0-9]{1,6}))?$`)
)

// errBadCommand marks a malformed command; it is reported before any other check.
var errBadCommand = errors.New("bad command")

// commandError is a well-formed command that cannot be carried out.
type commandError string

func (e commandError) Error() string { return string(e) }

const (
	errUnknownAccount   = commandError("unknown account")
	errAccountExists    = commandError("account exists")
	errFrozen           = commandError("account frozen")
	errInsufficient     = commandError("insufficient funds")
	errLimitExceeded    = commandError("limit exceeded")
	errSameAccount      = commandError("same account")
	errDuplicateAccount = commandError("duplicate account")
	errTooSmall         = commandError("amount too small")
	errUnknownHold      = commandError("unknown hold")
	errBalanceNotZero   = commandError("balance not zero")
	errHoldsPending     = commandError("holds pending")
	errUnknownCurrency  = commandError("unknown currency")
	errBaseCurrency     = commandError("base currency")
)

// roundHalfEven rounds num/den (den > 0) to the nearest integer, ties to even.
func roundHalfEven(num, den int64) int64 {
	// Go's division truncates toward zero; shift to floor so the remainder is never negative.
	q, r := num/den, num%den
	if r < 0 {
		q--
		r += den
	}
	if 2*r > den || (2*r == den && q%2 != 0) {
		q++
	}
	return q
}

func formatMoney(cents int64, signed bool) string {
	sign := ""
	if cents < 0 {
		sign = "-"
		cents = -cents
	} else if signed && cents > 0 {
		sign = "+"
	}
	return fmt.Sprintf("%s%d.%02d", sign, cents/100, cents%100)
}

func parseName(s string) (string, error) {
	if !nameRe.MatchString(s) {
		return "", errBadCommand
	}
	return s, nil
}

func parseAmount(s string, allowZero bool) (int64, error) {
	m := amountRe.FindStringSubmatch(s)
	if m == nil {
		return 0, errBadCommand
	}
	whole, _ := strconv.ParseInt(m[1], 10, 64)
	cents := whole * 100
	if m[2] != "" {
		part, _ := strconv.ParseInt(m[2], 10, 64)
		cents += part
	}
	if cents > capCents || (cents == 0 && !allowZero) {
		return 0, errBadCommand
	}
	return cents, nil
}

func parseCount(s string) (int64, error) {
	if !countRe.MatchString(s) {
		return 0, errBadCommand
	}
	return strconv.ParseInt(s, 10, 64)
}

func parseCurrency(s string) (string, error) {
	if !currRe.MatchString(s) {
		return "", errBadCommand
	}
	return s, nil
}

func parseRate(s string) (int64, error) {
	m := rateRe.FindStringSubmatch(s)
	if m == nil {
		return 0, errBadCommand
	}
	whole, _ := strconv.ParseInt(m[1], 10, 64)
	frac, _ := strconv.ParseInt((m[2] + "000000")[:6], 10, 64)
	v := whole*rateOne + frac
	if v < minRate || v > maxRate {
		return 0, errBadCommand
	}
	return v, nil
}

func parseBasisPoints(s string) (int64, error) {
	if !basisRe.MatchString(s) {
		return 0, errBadCommand
	}
	v, _ := strconv.ParseInt(s, 10, 64)
	if v > maxBasisPoints || v < -maxBasisPoints {
		return 0, errBadCommand
	}
	return v, nil
}

type entry struct {
	line  int
	kind  string
	cents int64
}

type account struct {
	name     string
	currency string
	limit    int64
	balance  int64
	held     int64
	holds    int
	frozen   bool
	history  []entry
}

func (a *account) available() int64 { return a.balance - a.held }

// suffix is what lines about the account end with: its currency, unless that is the base.
func (a *account) suffix() string {
	if a.currency == baseCurrency {
		return ""
	}
	return " " + a.currency
}

func (a *account) checkActive() error {
	if a.frozen {
		return errFrozen
	}
	return nil
}

func (a *account) checkDebit(cents int64) error {
	if a.available()-cents < -a.limit {
		return errInsufficient
	}
	return nil
}

func (a *account) checkCredit(cents int64) error {
	if a.balance+cents > capCents {
		return errLimitExceeded
	}
	return nil
}

func (a *account) post(line int, kind string, cents int64) {
	a.balance += cents
	a.history = append(a.history, entry{line, kind, cents})
}

type hold struct {
	account string
	cents   int64
}

type ledger struct {
	accounts map[string]*account
	holds    map[int64]*hold
	rates    map[string]int64
	nextHold int64
	out      []string
}

type handler func(l *ledger, line int, args []string) error

var commands map[string]handler

func init() {
	commands = map[string]handler{
		"open":     (*ledger).open,
		"close":    (*ledger).close,
		"deposit":  (*ledger).deposit,
		"withdraw": (*ledger).withdraw,
		"transfer": (*ledger).transfer,
		"split":    (*ledger).split,
		"interest": (*ledger).interest,
		"accrue":   (*ledger).accrue,
		"hold":     (*ledger).hold,
		"release":  (*ledger).release,
		"capture":  (*ledger).capture,
		"limit":    (*ledger).setLimit,
		"rename":   (*ledger).rename,
		"holds":    (*ledger).listHolds,
		"top":      (*ledger).top,
		"rate":     (*ledger).setRate,
		"report":   (*ledger).report,
		"freeze": func(l *ledger, line int, args []string) error {
			return l.setFrozen(args, true)
		},
		"unfreeze": func(l *ledger, line int, args []string) error {
			return l.setFrozen(args, false)
		},
		"show":    (*ledger).show,
		"history": (*ledger).showHistory,
	}
}

func newLedger() *ledger {
	return &ledger{
		accounts: map[string]*account{},
		holds:    map[int64]*hold{},
		rates:    map[string]int64{baseCurrency: rateOne},
		nextHold: 1,
	}
}

func (l *ledger) emit(format string, args ...any) {
	l.out = append(l.out, fmt.Sprintf(format, args...))
}

func (l *ledger) run(line int, text string) {
	fields := strings.FieldsFunc(text, func(r rune) bool { return r == ' ' || r == '\t' })
	if len(fields) == 0 || strings.HasPrefix(fields[0], "#") {
		return
	}
	err := errBadCommand
	if h, ok := commands[fields[0]]; ok {
		err = h(l, line, fields[1:])
	}
	if err != nil {
		l.emit("error %d: %s", line, err)
	}
}

func (l *ledger) account(name string) (*account, error) {
	a, ok := l.accounts[name]
	if !ok {
		return nil, errUnknownAccount
	}
	return a, nil
}

// convert takes cents from one currency to another at the current rates.
func (l *ledger) convert(cents int64, from, to string) int64 {
	if from == to {
		return cents
	}
	return roundHalfEven(cents*l.rates[from], l.rates[to])
}

func (l *ledger) totalIn(currency string) int64 {
	var total int64
	for _, a := range l.accounts {
		total += l.convert(a.balance, a.currency, currency)
	}
	return total
}

func arity(args []string, low, high int) error {
	if len(args) < low || len(args) > high {
		return errBadCommand
	}
	return nil
}

// nameAndAmount parses the common "A X" argument shape with a positive amount.
func nameAndAmount(args []string) (string, int64, error) {
	if err := arity(args, 2, 2); err != nil {
		return "", 0, err
	}
	name, err := parseName(args[0])
	if err != nil {
		return "", 0, err
	}
	cents, err := parseAmount(args[1], false)
	return name, cents, err
}

// activeAccount looks an account up and checks that it is not frozen.
func (l *ledger) activeAccount(name string) (*account, error) {
	a, err := l.account(name)
	if err != nil {
		return nil, err
	}
	return a, a.checkActive()
}

func (l *ledger) open(line int, args []string) error {
	if err := arity(args, 1, 3); err != nil {
		return err
	}
	name, err := parseName(args[0])
	if err != nil {
		return err
	}
	rest, currency := args[1:], baseCurrency
	if len(rest) > 0 && currRe.MatchString(rest[0]) {
		currency, rest = rest[0], rest[1:]
	}
	var limit int64
	switch len(rest) {
	case 0:
	case 1:
		if limit, err = parseAmount(rest[0], true); err != nil {
			return err
		}
	default:
		return errBadCommand
	}
	if _, ok := l.accounts[name]; ok {
		return errAccountExists
	}
	if _, ok := l.rates[currency]; !ok {
		return errUnknownCurrency
	}
	l.accounts[name] = &account{name: name, currency: currency, limit: limit}
	return nil
}

func (l *ledger) close(line int, args []string) error {
	if err := arity(args, 1, 1); err != nil {
		return err
	}
	name, err := parseName(args[0])
	if err != nil {
		return err
	}
	a, err := l.account(name)
	if err != nil {
		return err
	}
	if a.balance != 0 {
		return errBalanceNotZero
	}
	if a.holds > 0 {
		return errHoldsPending
	}
	delete(l.accounts, name)
	return nil
}

func (l *ledger) deposit(line int, args []string) error {
	name, cents, err := nameAndAmount(args)
	if err != nil {
		return err
	}
	a, err := l.activeAccount(name)
	if err != nil {
		return err
	}
	if err := a.checkCredit(cents); err != nil {
		return err
	}
	a.post(line, "deposit", cents)
	return nil
}

func (l *ledger) withdraw(line int, args []string) error {
	name, cents, err := nameAndAmount(args)
	if err != nil {
		return err
	}
	a, err := l.activeAccount(name)
	if err != nil {
		return err
	}
	if err := a.checkDebit(cents); err != nil {
		return err
	}
	a.post(line, "withdraw", -cents)
	return nil
}

func (l *ledger) transfer(line int, args []string) error {
	if err := arity(args, 3, 3); err != nil {
		return err
	}
	var names [2]string
	for i := range names {
		n, err := parseName(args[i])
		if err != nil {
			return err
		}
		names[i] = n
	}
	cents, err := parseAmount(args[2], false)
	if err != nil {
		return err
	}
	src, err := l.account(names[0])
	if err != nil {
		return err
	}
	dst, err := l.account(names[1])
	if err != nil {
		return err
	}
	if src == dst {
		return errSameAccount
	}
	if err := src.checkActive(); err != nil {
		return err
	}
	if err := dst.checkActive(); err != nil {
		return err
	}
	if err := src.checkDebit(cents); err != nil {
		return err
	}
	received := l.convert(cents, src.currency, dst.currency)
	if received == 0 {
		return errTooSmall
	}
	if err := dst.checkCredit(received); err != nil {
		return err
	}
	src.post(line, "transfer", -cents)
	dst.post(line, "transfer", received)
	return nil
}

func (l *ledger) split(line int, args []string) error {
	if err := arity(args, 3, maxSplit+2); err != nil {
		return err
	}
	srcName, err := parseName(args[0])
	if err != nil {
		return err
	}
	cents, err := parseAmount(args[1], false)
	if err != nil {
		return err
	}
	names := args[2:]
	for _, n := range names {
		if _, err := parseName(n); err != nil {
			return err
		}
	}
	src, err := l.account(srcName)
	if err != nil {
		return err
	}
	targets := make([]*account, len(names))
	for i, n := range names {
		if targets[i], err = l.account(n); err != nil {
			return err
		}
	}
	seen := map[string]bool{}
	duplicate := false
	for _, n := range names {
		if n == srcName {
			return errSameAccount
		}
		duplicate = duplicate || seen[n]
		seen[n] = true
	}
	if duplicate {
		return errDuplicateAccount
	}
	for _, a := range append([]*account{src}, targets...) {
		if err := a.checkActive(); err != nil {
			return err
		}
	}
	if err := src.checkDebit(cents); err != nil {
		return err
	}
	k := int64(len(targets))
	shares := make([]int64, len(targets))
	for i := range shares {
		shares[i] = cents / k
		if int64(i) < cents%k {
			shares[i]++
		}
		shares[i] = l.convert(shares[i], src.currency, targets[i].currency)
		if shares[i] == 0 {
			return errTooSmall
		}
	}
	for i, a := range targets {
		if err := a.checkCredit(shares[i]); err != nil {
			return err
		}
	}
	src.post(line, "split", -cents)
	for i, a := range targets {
		a.post(line, "split", shares[i])
	}
	return nil
}

func (l *ledger) interest(line int, args []string) error {
	if err := arity(args, 2, 2); err != nil {
		return err
	}
	name, err := parseName(args[0])
	if err != nil {
		return err
	}
	bp, err := parseBasisPoints(args[1])
	if err != nil {
		return err
	}
	a, err := l.activeAccount(name)
	if err != nil {
		return err
	}
	return l.addInterest(line, a, bp)
}

func (l *ledger) accrue(line int, args []string) error {
	if err := arity(args, 1, 1); err != nil {
		return err
	}
	bp, err := parseBasisPoints(args[0])
	if err != nil {
		return err
	}
	for _, name := range l.sortedNames() {
		a := l.accounts[name]
		if !a.frozen {
			// An account whose balance would leave the range is skipped, not an error.
			_ = l.addInterest(line, a, bp)
		}
	}
	return nil
}

func (l *ledger) addInterest(line int, a *account, bp int64) error {
	delta := roundHalfEven(a.balance*bp, basisPerWhole)
	if next := a.balance + delta; next > capCents || next < -capCents {
		return errLimitExceeded
	}
	if delta != 0 {
		a.post(line, "interest", delta)
	}
	l.emit("interest %s %s%s", a.name, formatMoney(delta, true), a.suffix())
	return nil
}

func (l *ledger) hold(line int, args []string) error {
	name, cents, err := nameAndAmount(args)
	if err != nil {
		return err
	}
	a, err := l.activeAccount(name)
	if err != nil {
		return err
	}
	if err := a.checkDebit(cents); err != nil {
		return err
	}
	a.held += cents
	a.holds++
	l.holds[l.nextHold] = &hold{account: name, cents: cents}
	l.emit("hold %d", l.nextHold)
	l.nextHold++
	return nil
}

func (l *ledger) findHold(args []string) (int64, *hold, error) {
	if err := arity(args, 1, 1); err != nil {
		return 0, nil, err
	}
	id, err := parseCount(args[0])
	if err != nil {
		return 0, nil, err
	}
	h, ok := l.holds[id]
	if !ok {
		return 0, nil, errUnknownHold
	}
	return id, h, nil
}

func (l *ledger) dropHold(id int64, h *hold) {
	a := l.accounts[h.account]
	a.held -= h.cents
	a.holds--
	delete(l.holds, id)
}

func (l *ledger) release(line int, args []string) error {
	id, h, err := l.findHold(args)
	if err != nil {
		return err
	}
	l.dropHold(id, h)
	return nil
}

func (l *ledger) capture(line int, args []string) error {
	id, h, err := l.findHold(args)
	if err != nil {
		return err
	}
	a := l.accounts[h.account]
	if err := a.checkActive(); err != nil {
		return err
	}
	if a.balance-h.cents < -capCents {
		return errLimitExceeded
	}
	l.dropHold(id, h)
	a.post(line, "capture", -h.cents)
	return nil
}

func (l *ledger) setLimit(line int, args []string) error {
	if err := arity(args, 2, 2); err != nil {
		return err
	}
	name, err := parseName(args[0])
	if err != nil {
		return err
	}
	limit, err := parseAmount(args[1], true)
	if err != nil {
		return err
	}
	a, err := l.account(name)
	if err != nil {
		return err
	}
	a.limit = limit
	return nil
}

func (l *ledger) rename(line int, args []string) error {
	if err := arity(args, 2, 2); err != nil {
		return err
	}
	for _, n := range args {
		if _, err := parseName(n); err != nil {
			return err
		}
	}
	a, err := l.account(args[0])
	if err != nil {
		return err
	}
	if _, ok := l.accounts[args[1]]; ok {
		return errAccountExists
	}
	delete(l.accounts, args[0])
	a.name = args[1]
	l.accounts[a.name] = a
	// Holds name their account, so they must follow it.
	for _, h := range l.holds {
		if h.account == args[0] {
			h.account = a.name
		}
	}
	return nil
}

func (l *ledger) setFrozen(args []string, frozen bool) error {
	if err := arity(args, 1, 1); err != nil {
		return err
	}
	name, err := parseName(args[0])
	if err != nil {
		return err
	}
	a, err := l.account(name)
	if err != nil {
		return err
	}
	a.frozen = frozen
	return nil
}

// namedAccount parses a single account-name argument and looks it up.
func (l *ledger) namedAccount(args []string) (*account, error) {
	if err := arity(args, 1, 1); err != nil {
		return nil, err
	}
	name, err := parseName(args[0])
	if err != nil {
		return nil, err
	}
	return l.account(name)
}

func (l *ledger) show(line int, args []string) error {
	a, err := l.namedAccount(args)
	if err != nil {
		return err
	}
	text := fmt.Sprintf("%s balance=%s available=%s limit=%s holds=%d", a.name, formatMoney(a.balance, false),
		formatMoney(a.available(), false), formatMoney(a.limit, false), a.holds)
	if a.frozen {
		text += " frozen"
	}
	l.out = append(l.out, text+a.suffix())
	return nil
}

func (l *ledger) listHolds(line int, args []string) error {
	a, err := l.namedAccount(args)
	if err != nil {
		return err
	}
	var ids []int64
	for id, h := range l.holds {
		if h.account == a.name {
			ids = append(ids, id)
		}
	}
	if len(ids) == 0 {
		l.emit("%s no holds", a.name)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	for _, id := range ids {
		l.emit("%s hold %d %s%s", a.name, id, formatMoney(l.holds[id].cents, false), a.suffix())
	}
	return nil
}

func (l *ledger) top(line int, args []string) error {
	if err := arity(args, 1, 1); err != nil {
		return err
	}
	count, err := parseCount(args[0])
	if err != nil {
		return err
	}
	ranked := make([]*account, 0, len(l.accounts))
	for _, a := range l.accounts {
		ranked = append(ranked, a)
	}
	value := make(map[*account]int64, len(ranked))
	for _, a := range ranked {
		value[a] = l.convert(a.balance, a.currency, baseCurrency)
	}
	sort.Slice(ranked, func(i, j int) bool {
		if value[ranked[i]] != value[ranked[j]] {
			return value[ranked[i]] > value[ranked[j]]
		}
		return ranked[i].name < ranked[j].name
	})
	for i, a := range ranked {
		if int64(i) >= count {
			break
		}
		l.emit("top %d %s %s%s", i+1, a.name, formatMoney(a.balance, false), a.suffix())
	}
	return nil
}

func (l *ledger) showHistory(line int, args []string) error {
	if err := arity(args, 2, 2); err != nil {
		return err
	}
	name, err := parseName(args[0])
	if err != nil {
		return err
	}
	count, err := parseCount(args[1])
	if err != nil {
		return err
	}
	a, err := l.account(name)
	if err != nil {
		return err
	}
	if len(a.history) == 0 {
		l.emit("%s no history", name)
	}
	for i := len(a.history) - 1; i >= 0 && int64(len(a.history)-i) <= count; i-- {
		e := a.history[i]
		l.emit("%s %d %s %s%s", name, e.line, e.kind, formatMoney(e.cents, true), a.suffix())
	}
	return nil
}

func (l *ledger) setRate(line int, args []string) error {
	if err := arity(args, 2, 2); err != nil {
		return err
	}
	currency, err := parseCurrency(args[0])
	if err != nil {
		return err
	}
	rate, err := parseRate(args[1])
	if err != nil {
		return err
	}
	if currency == baseCurrency {
		return errBaseCurrency
	}
	l.rates[currency] = rate
	return nil
}

func (l *ledger) report(line int, args []string) error {
	if err := arity(args, 1, 1); err != nil {
		return err
	}
	currency, err := parseCurrency(args[0])
	if err != nil {
		return err
	}
	if _, ok := l.rates[currency]; !ok {
		return errUnknownCurrency
	}
	l.emit("report %s %s", currency, formatMoney(l.totalIn(currency), false))
	return nil
}

func (l *ledger) sortedNames() []string {
	names := make([]string, 0, len(l.accounts))
	for name := range l.accounts {
		names = append(names, name)
	}
	sort.Strings(names)
	return names
}

func (l *ledger) finish() []string {
	var held int64
	for _, name := range l.sortedNames() {
		a := l.accounts[name]
		l.emit("%s %s%s", name, formatMoney(a.balance, false), a.suffix())
	}
	for _, h := range l.holds {
		held += l.convert(h.cents, l.accounts[h.account].currency, baseCurrency)
	}
	l.emit("holds %d %s", len(l.holds), formatMoney(held, false))
	l.emit("total %s", formatMoney(l.totalIn(baseCurrency), false))
	return l.out
}

func main() {
	data, err := io.ReadAll(bufio.NewReader(os.Stdin))
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	lines := strings.Split(string(data), "\n")
	// A final newline ends the last line rather than starting another.
	if n := len(lines); n > 0 && lines[n-1] == "" {
		lines = lines[:n-1]
	}
	l := newLedger()
	for i, text := range lines {
		l.run(i+1, text)
	}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, s := range l.finish() {
		fmt.Fprintln(w, s)
	}
}
