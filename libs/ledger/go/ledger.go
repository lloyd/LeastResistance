// Package ledger keeps double-entry books in integer minor units. See ledger.md.
package ledger

import (
	"errors"
	"fmt"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

const (
	fixtureFile   = "ledger_fixture.txt"
	stateFile     = "ledger_state.txt"
	accountMax    = 48
	amountMax     = int64(1_000_000_000)
	rateMax       = int64(1_000_000)
	scaleMax      = int64(4)
	currenciesMax = 16
	draftsMax     = 8
	linesMax      = 20
	pageMax       = int64(100)
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid    = errors.New("invalid")
	ErrNotFound   = errors.New("not_found")
	ErrConflict   = errors.New("conflict")
	ErrUnbalanced = errors.New("unbalanced")
	ErrClosed     = errors.New("closed")
	ErrRetryable  = errors.New("retryable")
)

var (
	codeRe    = regexp.MustCompile(`^[A-Z]{3}$`)
	accountRe = regexp.MustCompile(`^[a-z][a-z0-9_]{0,15}(:[a-z][a-z0-9_]{0,15}){0,3}$`)
	keyRe     = regexp.MustCompile(`^[a-z0-9][a-z0-9_.:-]{0,39}$`)
	memoRe    = regexp.MustCompile(`^[a-z0-9_.:-]{1,32}$`)
	types     = []string{"asset", "liability", "equity", "income", "expense"}
)

// Line is one line of a draft or entry: an account and a signed amount.
type Line struct {
	Account string
	Amount  int64
}

// Keyed is an idempotency key and the sequence number of its entry.
type Keyed struct {
	Key string
	Seq int64
}

// Hit is one of an account's lines: the entry's sequence number and the amount.
type Hit struct {
	Seq    int64
	Amount int64
}

// Rate converts base minor units to quote minor units as amount * Num / Den.
type Rate struct {
	Num int64
	Den int64
}

type account struct {
	kind     string
	currency string
	closed   bool
}

type entry struct {
	seq      int64
	date     int64
	key      string
	memo     string
	reverses int64
	lines    []Line
}

type draft struct {
	memo  string
	lines []Line
}

type pair struct{ base, quote string }

// Client is a connection to the store.
type Client struct {
	currencies map[string]int64
	rates      map[pair]Rate
	accounts   map[string]*account
	periods    map[int64]bool
	entries    []*entry
	drafts     map[int64]*draft
	faults     map[int64]string
	attempts   int64
	next       int64
	save       string
	calls      int
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func atoi(f []string, i int) int64 {
	if i >= len(f) {
		return 0
	}
	v, _ := strconv.ParseInt(f[i], 10, 64)
	return v
}

func field(f []string, i int) string {
	if i >= len(f) {
		return ""
	}
	return f[i]
}

func parse(text string) *Client {
	c := &Client{
		currencies: map[string]int64{},
		rates:      map[pair]Rate{},
		accounts:   map[string]*account{},
		periods:    map[int64]bool{},
		drafts:     map[int64]*draft{},
		faults:     map[int64]string{},
		next:       1,
	}
	// Lines attach to the entry or draft most recently read.
	var lines *[]Line
	for _, raw := range strings.Split(text, "\n") {
		f := strings.Fields(raw)
		if len(f) == 0 {
			continue
		}
		switch f[0] {
		case "currency":
			c.currencies[field(f, 1)] = atoi(f, 2)
		case "rate":
			c.rates[pair{field(f, 1), field(f, 2)}] = Rate{atoi(f, 3), atoi(f, 4)}
		case "account":
			c.accounts[field(f, 1)] = &account{field(f, 2), field(f, 3), field(f, 4) == "closed"}
		case "period":
			c.periods[atoi(f, 1)] = true
		case "entry":
			key := field(f, 3)
			if key == "-" {
				key = ""
			}
			e := &entry{seq: atoi(f, 1), date: atoi(f, 2), key: key, memo: field(f, 4), reverses: atoi(f, 5)}
			c.entries = append(c.entries, e)
			lines = &e.lines
		case "draft":
			d := &draft{memo: field(f, 2)}
			c.drafts[atoi(f, 1)] = d
			lines = &d.lines
		case "line":
			if lines != nil {
				*lines = append(*lines, Line{field(f, 1), atoi(f, 2)})
			}
		case "fault":
			c.faults[atoi(f, 1)] = field(f, 2)
		case "attempts":
			c.attempts = atoi(f, 1)
		}
	}
	for id := range c.drafts {
		c.next = max(c.next, id+1)
	}
	return c
}

func sortedKeys[K int64 | string, V any](m map[K]V) []K {
	keys := make([]K, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Slice(keys, func(i, j int) bool { return keys[i] < keys[j] })
	return keys
}

func (c *Client) dump() string {
	var b strings.Builder
	for _, code := range sortedKeys(c.currencies) {
		fmt.Fprintf(&b, "currency %s %d\n", code, c.currencies[code])
	}
	pairs := make([]pair, 0, len(c.rates))
	for p := range c.rates {
		pairs = append(pairs, p)
	}
	sort.Slice(pairs, func(i, j int) bool {
		if pairs[i].base != pairs[j].base {
			return pairs[i].base < pairs[j].base
		}
		return pairs[i].quote < pairs[j].quote
	})
	for _, p := range pairs {
		r := c.rates[p]
		fmt.Fprintf(&b, "rate %s %s %d %d\n", p.base, p.quote, r.Num, r.Den)
	}
	for _, name := range sortedKeys(c.accounts) {
		a := c.accounts[name]
		state := "open"
		if a.closed {
			state = "closed"
		}
		fmt.Fprintf(&b, "account %s %s %s %s\n", name, a.kind, a.currency, state)
	}
	for _, p := range sortedKeys(c.periods) {
		fmt.Fprintf(&b, "period %d\n", p)
	}
	for _, e := range c.entries {
		key := e.key
		if key == "" {
			key = "-"
		}
		fmt.Fprintf(&b, "entry %d %d %s %s %d\n", e.seq, e.date, key, e.memo, e.reverses)
		for _, l := range e.lines {
			fmt.Fprintf(&b, "line %s %d\n", l.Account, l.Amount)
		}
	}
	for _, id := range sortedKeys(c.drafts) {
		d := c.drafts[id]
		fmt.Fprintf(&b, "draft %d %s\n", id, d.memo)
		for _, l := range d.lines {
			fmt.Fprintf(&b, "line %s %d\n", l.Account, l.Amount)
		}
	}
	for _, n := range sortedKeys(c.faults) {
		fmt.Fprintf(&b, "fault %d %s\n", n, c.faults[n])
	}
	fmt.Fprintf(&b, "attempts %d\n", c.attempts)
	return b.String()
}

func (c *Client) done() {
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func validDate(d int64) bool {
	return d/10000 >= 1900 && d/10000 <= 2999 && d/100%100 >= 1 && d/100%100 <= 12 && d%100 >= 1 && d%100 <= 31
}

func validPeriod(p int64) bool {
	return p/100 >= 1900 && p/100 <= 2999 && p%100 >= 1 && p%100 <= 12
}

func checkCode(code string) error {
	if !codeRe.MatchString(code) {
		return fail(ErrInvalid, "bad currency code %q", code)
	}
	return nil
}

func checkAccount(name string) error {
	if len(name) > accountMax || !accountRe.MatchString(name) {
		return fail(ErrInvalid, "bad account name %q", name)
	}
	return nil
}

func checkLimit(limit int64) error {
	if limit < 1 || limit > pageMax {
		return fail(ErrInvalid, "bad limit %d", limit)
	}
	return nil
}

func checkAmount(amount int64) error {
	if amount < -amountMax || amount > amountMax {
		return fail(ErrInvalid, "bad amount %d", amount)
	}
	return nil
}

func checkPostKey(key string) error {
	if key != "" && !keyRe.MatchString(key) {
		return fail(ErrInvalid, "bad key %q", key)
	}
	return nil
}

func checkDate(date int64) error {
	if !validDate(date) {
		return fail(ErrInvalid, "bad date %d", date)
	}
	return nil
}

func checkPeriod(period int64) error {
	if !validPeriod(period) {
		return fail(ErrInvalid, "bad period %d", period)
	}
	return nil
}

func parentOf(name string) string {
	if i := strings.LastIndexByte(name, ':'); i >= 0 {
		return name[:i]
	}
	return ""
}

func (c *Client) needCurrency(code string) error {
	if _, ok := c.currencies[code]; !ok {
		return fail(ErrNotFound, "no currency %s", code)
	}
	return nil
}

func (c *Client) account(name string) (*account, error) {
	a, ok := c.accounts[name]
	if !ok {
		return nil, fail(ErrNotFound, "no account %s", name)
	}
	return a, nil
}

func (c *Client) draft(id int64) (*draft, error) {
	d, ok := c.drafts[id]
	if !ok {
		return nil, fail(ErrNotFound, "no draft %d", id)
	}
	return d, nil
}

func (c *Client) entry(seq int64) (*entry, error) {
	if seq < 1 || seq > int64(len(c.entries)) {
		return nil, fail(ErrNotFound, "no entry %d", seq)
	}
	return c.entries[seq-1], nil
}

func (c *Client) byKey(key string) int64 {
	if key == "" {
		return 0
	}
	for _, e := range c.entries {
		if e.key == key {
			return e.seq
		}
	}
	return 0
}

func (c *Client) checkAsOf(asOf int64) error {
	if asOf < 0 || asOf > int64(len(c.entries)) {
		return fail(ErrInvalid, "bad sequence number %d", asOf)
	}
	return nil
}

func (c *Client) sum(asOf int64, match func(string) bool) int64 {
	total := int64(0)
	for _, e := range c.entries[:asOf] {
		for _, l := range e.lines {
			if match(l.Account) {
				total += l.Amount
			}
		}
	}
	return total
}

func (c *Client) anyClosed(lines []Line) error {
	for _, l := range lines {
		if a := c.accounts[l.Account]; a != nil && a.closed {
			return fail(ErrClosed, "account %s is closed", l.Account)
		}
	}
	return nil
}

// commit is the step every write shares: count the attempt, apply any
// scripted fault, then append the entry. A lost reply still commits, so a
// retry with the same key finds the entry.
func (c *Client) commit(date int64, key, memo string, reverses int64, lines []Line, draftID int64) (int64, error) {
	c.attempts++
	fault := c.faults[c.attempts]
	if fault == "fail" {
		return 0, fail(ErrRetryable, "attempt %d failed", c.attempts)
	}
	seq := int64(len(c.entries)) + 1
	c.entries = append(c.entries, &entry{seq, date, key, memo, reverses, append([]Line{}, lines...)})
	if draftID != 0 {
		delete(c.drafts, draftID)
	}
	if fault == "lost" {
		return 0, fail(ErrRetryable, "attempt %d lost its reply", c.attempts)
	}
	return seq, nil
}

// @@lg_add_currency adds a currency.
func (c *Client) @@lg_add_currency(«code string, scale int64») error {
	c.calls++
	defer c.done()
	if err := checkCode(code); err != nil {
		return err
	}
	if scale < 0 || scale > scaleMax {
		return fail(ErrInvalid, "bad scale %d", scale)
	}
	if _, ok := c.currencies[code]; ok {
		return fail(ErrConflict, "currency %s exists", code)
	}
	if len(c.currencies) >= currenciesMax {
		return fail(ErrConflict, "too many currencies")
	}
	c.currencies[code] = scale
	return nil
}

// @@lg_currency_scale returns a currency's scale.
func (c *Client) @@lg_currency_scale(«code string») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkCode(code); err != nil {
		return 0, err
	}
	if err := c.needCurrency(code); err != nil {
		return 0, err
	}
	return c.currencies[code], nil
}

// @@lg_currencies returns every currency code, ascending.
func (c *Client) @@lg_currencies() ([]string, error) {
	c.calls++
	defer c.done()
	return sortedKeys(c.currencies), nil
}

// @@lg_drop_currency removes a currency no account or rate uses.
func (c *Client) @@lg_drop_currency(«code string») error {
	c.calls++
	defer c.done()
	if err := checkCode(code); err != nil {
		return err
	}
	if err := c.needCurrency(code); err != nil {
		return err
	}
	for _, a := range c.accounts {
		if a.currency == code {
			return fail(ErrConflict, "currency %s has accounts", code)
		}
	}
	for p := range c.rates {
		if p.base == code || p.quote == code {
			return fail(ErrConflict, "currency %s has rates", code)
		}
	}
	delete(c.currencies, code)
	return nil
}

// @@lg_set_rate sets the rate from base to quote.
func (c *Client) @@lg_set_rate(«base string, quote string, num int64, den int64») error {
	c.calls++
	defer c.done()
	if err := checkCode(base); err != nil {
		return err
	}
	if err := checkCode(quote); err != nil {
		return err
	}
	if base == quote {
		return fail(ErrInvalid, "a rate needs two currencies")
	}
	for _, v := range []int64{num, den} {
		if v < 1 || v > rateMax {
			return fail(ErrInvalid, "bad rate term %d", v)
		}
	}
	if err := c.needCurrency(base); err != nil {
		return err
	}
	if err := c.needCurrency(quote); err != nil {
		return err
	}
	c.rates[pair{base, quote}] = Rate{num, den}
	return nil
}

func (c *Client) findRate(base, quote string) (Rate, error) {
	if err := checkCode(base); err != nil {
		return Rate{}, err
	}
	if err := checkCode(quote); err != nil {
		return Rate{}, err
	}
	if err := c.needCurrency(base); err != nil {
		return Rate{}, err
	}
	if err := c.needCurrency(quote); err != nil {
		return Rate{}, err
	}
	r, ok := c.rates[pair{base, quote}]
	if !ok {
		return Rate{}, fail(ErrNotFound, "no rate %s %s", base, quote)
	}
	return r, nil
}

// @@lg_rate returns the rate from base to quote.
func (c *Client) @@lg_rate(«base string, quote string») (Rate, error) {
	c.calls++
	defer c.done()
	return c.findRate(base, quote)
}

// @@lg_drop_rate removes the rate from base to quote.
func (c *Client) @@lg_drop_rate(«base string, quote string») error {
	c.calls++
	defer c.done()
	if _, err := c.findRate(base, quote); err != nil {
		return err
	}
	delete(c.rates, pair{base, quote})
	return nil
}

// @@lg_convert converts an amount from base to quote, rounding half to even.
func (c *Client) @@lg_convert(«base string, quote string, amount int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkCode(base); err != nil {
		return 0, err
	}
	if err := checkCode(quote); err != nil {
		return 0, err
	}
	if err := checkAmount(amount); err != nil {
		return 0, err
	}
	if err := c.needCurrency(base); err != nil {
		return 0, err
	}
	if err := c.needCurrency(quote); err != nil {
		return 0, err
	}
	if base == quote {
		return amount, nil
	}
	r, err := c.findRate(base, quote)
	if err != nil {
		return 0, err
	}
	abs := amount
	if abs < 0 {
		abs = -abs
	}
	p := abs * r.Num
	q, rem := p/r.Den, p%r.Den
	if 2*rem > r.Den || (2*rem == r.Den && q%2 == 1) {
		q++
	}
	if amount < 0 {
		return -q, nil
	}
	return q, nil
}

// @@lg_open_account opens an account.
func (c *Client) @@lg_open_account(«name string, kind string, currency string») error {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return err
	}
	known := false
	for _, t := range types {
		known = known || t == kind
	}
	if !known {
		return fail(ErrInvalid, "bad account type %q", kind)
	}
	if err := checkCode(currency); err != nil {
		return err
	}
	if err := c.needCurrency(currency); err != nil {
		return err
	}
	parent := parentOf(name)
	if parent != "" {
		if _, err := c.account(parent); err != nil {
			return err
		}
	}
	if _, ok := c.accounts[name]; ok {
		return fail(ErrConflict, "account %s exists", name)
	}
	if p := c.accounts[parent]; p != nil {
		if p.kind != kind || p.currency != currency {
			return fail(ErrConflict, "account %s differs from its parent", name)
		}
		if p.closed {
			return fail(ErrClosed, "account %s is closed", parent)
		}
	}
	c.accounts[name] = &account{kind, currency, false}
	return nil
}

// @@lg_account_type returns an account's type.
func (c *Client) @@lg_account_type(«name string») (string, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return "", err
	}
	a, err := c.account(name)
	if err != nil {
		return "", err
	}
	return a.kind, nil
}

// @@lg_account_currency returns an account's currency code.
func (c *Client) @@lg_account_currency(«name string») (string, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return "", err
	}
	a, err := c.account(name)
	if err != nil {
		return "", err
	}
	return a.currency, nil
}

// @@lg_account_exists reports whether an account exists, open or closed.
func (c *Client) @@lg_account_exists(«name string») (bool, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return false, err
	}
	_, ok := c.accounts[name]
	return ok, nil
}

// @@lg_account_closed reports whether an account is closed.
func (c *Client) @@lg_account_closed(«name string») (bool, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return false, err
	}
	a, err := c.account(name)
	if err != nil {
		return false, err
	}
	return a.closed, nil
}

// @@lg_close_account closes an account with a zero balance and no open account below it.
func (c *Client) @@lg_close_account(«name string») error {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return err
	}
	a, err := c.account(name)
	if err != nil {
		return err
	}
	if a.closed {
		return fail(ErrConflict, "account %s is already closed", name)
	}
	if c.sum(int64(len(c.entries)), func(x string) bool { return x == name }) != 0 {
		return fail(ErrConflict, "account %s has a balance", name)
	}
	for k, v := range c.accounts {
		if strings.HasPrefix(k, name+":") && !v.closed {
			return fail(ErrConflict, "account %s has open children", name)
		}
	}
	a.closed = true
	return nil
}

// @@lg_reopen_account reopens a closed account.
func (c *Client) @@lg_reopen_account(«name string») error {
	c.calls++
	defer c.done()
	if err := checkAccount(name); err != nil {
		return err
	}
	a, err := c.account(name)
	if err != nil {
		return err
	}
	if !a.closed {
		return fail(ErrConflict, "account %s is open", name)
	}
	parent := parentOf(name)
	if p := c.accounts[parent]; p != nil && p.closed {
		return fail(ErrClosed, "account %s is closed", parent)
	}
	a.closed = false
	return nil
}

// @@lg_children returns the accounts directly below parent ("" for the top level), ascending, paged.
func (c *Client) @@lg_children(«parent string, after string, limit int64») ([]string, error) {
	c.calls++
	defer c.done()
	if parent != "" {
		if err := checkAccount(parent); err != nil {
			return nil, err
		}
	}
	if err := checkLimit(limit); err != nil {
		return nil, err
	}
	prefix, depth := "", 0
	if parent != "" {
		if _, err := c.account(parent); err != nil {
			return nil, err
		}
		prefix, depth = parent+":", strings.Count(parent, ":")+1
	}
	out := []string{}
	for _, n := range sortedKeys(c.accounts) {
		if int64(len(out)) < limit && strings.HasPrefix(n, prefix) && strings.Count(n, ":") == depth && n > after {
			out = append(out, n)
		}
	}
	return out, nil
}

// @@lg_accounts returns every account name, ascending, paged.
func (c *Client) @@lg_accounts(«after string, limit int64») ([]string, error) {
	c.calls++
	defer c.done()
	if err := checkLimit(limit); err != nil {
		return nil, err
	}
	out := []string{}
	for _, n := range sortedKeys(c.accounts) {
		if int64(len(out)) < limit && n > after {
			out = append(out, n)
		}
	}
	return out, nil
}

// @@lg_new_draft opens an empty draft and returns its number.
func (c *Client) @@lg_new_draft(«memo string») (int64, error) {
	c.calls++
	defer c.done()
	if !memoRe.MatchString(memo) {
		return 0, fail(ErrInvalid, "bad memo %q", memo)
	}
	if len(c.drafts) >= draftsMax {
		return 0, fail(ErrConflict, "too many open drafts")
	}
	id := c.next
	c.drafts[id] = &draft{memo: memo}
	c.next++
	return id, nil
}

// @@lg_draft_add adds a line to a draft.
func (c *Client) @@lg_draft_add(«draft int64, account string, amount int64») error {
	c.calls++
	defer c.done()
	if err := checkAccount(account); err != nil {
		return err
	}
	if err := checkAmount(amount); err != nil {
		return err
	}
	if amount == 0 {
		return fail(ErrInvalid, "a line needs a nonzero amount")
	}
	d, err := c.draft(draft)
	if err != nil {
		return err
	}
	a, err := c.account(account)
	if err != nil {
		return err
	}
	if a.closed {
		return fail(ErrClosed, "account %s is closed", account)
	}
	for _, l := range d.lines {
		if l.Account == account {
			return fail(ErrConflict, "account %s is already on the draft", account)
		}
	}
	if len(d.lines) >= linesMax {
		return fail(ErrConflict, "the draft is full")
	}
	d.lines = append(d.lines, Line{account, amount})
	return nil
}

// @@lg_draft_remove removes an account's line from a draft.
func (c *Client) @@lg_draft_remove(«draft int64, account string») error {
	c.calls++
	defer c.done()
	if err := checkAccount(account); err != nil {
		return err
	}
	d, err := c.draft(draft)
	if err != nil {
		return err
	}
	for i, l := range d.lines {
		if l.Account == account {
			d.lines = append(d.lines[:i], d.lines[i+1:]...)
			return nil
		}
	}
	return fail(ErrNotFound, "account %s is not on the draft", account)
}

// @@lg_draft_lines returns a draft's lines in order.
func (c *Client) @@lg_draft_lines(«draft int64») ([]Line, error) {
	c.calls++
	defer c.done()
	d, err := c.draft(draft)
	if err != nil {
		return nil, err
	}
	return append([]Line{}, d.lines...), nil
}

// @@lg_draft_imbalance returns the sum of a draft's lines in a currency.
func (c *Client) @@lg_draft_imbalance(«draft int64, currency string») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkCode(currency); err != nil {
		return 0, err
	}
	d, err := c.draft(draft)
	if err != nil {
		return 0, err
	}
	if err := c.needCurrency(currency); err != nil {
		return 0, err
	}
	total := int64(0)
	for _, l := range d.lines {
		if a := c.accounts[l.Account]; a != nil && a.currency == currency {
			total += l.Amount
		}
	}
	return total, nil
}

// @@lg_draft_discard discards a draft.
func (c *Client) @@lg_draft_discard(«draft int64») error {
	c.calls++
	defer c.done()
	if _, err := c.draft(draft); err != nil {
		return err
	}
	delete(c.drafts, draft)
	return nil
}

// @@lg_drafts returns the open draft numbers, ascending.
func (c *Client) @@lg_drafts() ([]int64, error) {
	c.calls++
	defer c.done()
	return sortedKeys(c.drafts), nil
}

// @@lg_post posts a draft as the next entry and returns its sequence number.
func (c *Client) @@lg_post(«draft int64, key string, date int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkPostKey(key); err != nil {
		return 0, err
	}
	if err := checkDate(date); err != nil {
		return 0, err
	}
	if seen := c.byKey(key); seen != 0 {
		return seen, nil
	}
	d, err := c.draft(draft)
	if err != nil {
		return 0, err
	}
	if c.periods[date/100] {
		return 0, fail(ErrClosed, "period %d is closed", date/100)
	}
	if len(d.lines) < 2 {
		return 0, fail(ErrInvalid, "an entry needs two lines")
	}
	if err := c.anyClosed(d.lines); err != nil {
		return 0, err
	}
	totals := map[string]int64{}
	for _, l := range d.lines {
		totals[c.accounts[l.Account].currency] += l.Amount
	}
	for _, t := range totals {
		if t != 0 {
			return 0, fail(ErrUnbalanced, "the lines do not sum to zero in every currency")
		}
	}
	return c.commit(date, key, d.memo, 0, d.lines, draft)
}

// @@lg_reverse posts the reversal of an entry and returns its sequence number.
func (c *Client) @@lg_reverse(«seq int64, key string, date int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkPostKey(key); err != nil {
		return 0, err
	}
	if err := checkDate(date); err != nil {
		return 0, err
	}
	if seen := c.byKey(key); seen != 0 {
		return seen, nil
	}
	e, err := c.entry(seq)
	if err != nil {
		return 0, err
	}
	if date < e.date {
		return 0, fail(ErrInvalid, "a reversal cannot predate its entry")
	}
	if c.periods[date/100] {
		return 0, fail(ErrClosed, "period %d is closed", date/100)
	}
	for _, x := range c.entries {
		if x.reverses == seq {
			return 0, fail(ErrConflict, "entry %d is already reversed", seq)
		}
	}
	if err := c.anyClosed(e.lines); err != nil {
		return 0, err
	}
	lines := make([]Line, len(e.lines))
	for i, l := range e.lines {
		lines[i] = Line{l.Account, -l.Amount}
	}
	return c.commit(date, key, e.memo, seq, lines, 0)
}

// @@lg_entry_by_key returns the sequence number of the entry with a key.
func (c *Client) @@lg_entry_by_key(«key string») (int64, error) {
	c.calls++
	defer c.done()
	if !keyRe.MatchString(key) {
		return 0, fail(ErrInvalid, "bad key %q", key)
	}
	seq := c.byKey(key)
	if seq == 0 {
		return 0, fail(ErrNotFound, "no entry with key %s", key)
	}
	return seq, nil
}

// @@lg_entry_date returns an entry's date.
func (c *Client) @@lg_entry_date(«seq int64») (int64, error) {
	c.calls++
	defer c.done()
	e, err := c.entry(seq)
	if err != nil {
		return 0, err
	}
	return e.date, nil
}

// @@lg_entry_memo returns an entry's memo.
func (c *Client) @@lg_entry_memo(«seq int64») (string, error) {
	c.calls++
	defer c.done()
	e, err := c.entry(seq)
	if err != nil {
		return "", err
	}
	return e.memo, nil
}

// @@lg_entry_key returns an entry's key, or "" if it has none.
func (c *Client) @@lg_entry_key(«seq int64») (string, error) {
	c.calls++
	defer c.done()
	e, err := c.entry(seq)
	if err != nil {
		return "", err
	}
	return e.key, nil
}

// @@lg_entry_lines returns an entry's lines in order.
func (c *Client) @@lg_entry_lines(«seq int64») ([]Line, error) {
	c.calls++
	defer c.done()
	e, err := c.entry(seq)
	if err != nil {
		return nil, err
	}
	return append([]Line{}, e.lines...), nil
}

// @@lg_entry_reverses returns the entry this one reverses, or 0.
func (c *Client) @@lg_entry_reverses(«seq int64») (int64, error) {
	c.calls++
	defer c.done()
	e, err := c.entry(seq)
	if err != nil {
		return 0, err
	}
	return e.reverses, nil
}

// @@lg_entry_reversed_by returns the entry that reverses this one, or 0.
func (c *Client) @@lg_entry_reversed_by(«seq int64») (int64, error) {
	c.calls++
	defer c.done()
	if _, err := c.entry(seq); err != nil {
		return 0, err
	}
	for _, x := range c.entries {
		if x.reverses == seq {
			return x.seq, nil
		}
	}
	return 0, nil
}

// @@lg_last_seq returns the last sequence number, or 0.
func (c *Client) @@lg_last_seq() (int64, error) {
	c.calls++
	defer c.done()
	return int64(len(c.entries)), nil
}

// @@lg_entries_dated returns sequence numbers after after of entries dated first to last, ascending.
func (c *Client) @@lg_entries_dated(«first int64, last int64, after int64, limit int64») ([]int64, error) {
	c.calls++
	defer c.done()
	if err := checkDate(first); err != nil {
		return nil, err
	}
	if err := checkDate(last); err != nil {
		return nil, err
	}
	if first > last {
		return nil, fail(ErrInvalid, "first date after last")
	}
	if err := checkLimit(limit); err != nil {
		return nil, err
	}
	out := []int64{}
	for _, e := range c.entries {
		if int64(len(out)) < limit && e.seq > after && first <= e.date && e.date <= last {
			out = append(out, e.seq)
		}
	}
	return out, nil
}

// @@lg_keys returns keys with a prefix that sort after after, ascending, with their sequence numbers.
func (c *Client) @@lg_keys(«prefix string, after string, limit int64») ([]Keyed, error) {
	c.calls++
	defer c.done()
	if err := checkLimit(limit); err != nil {
		return nil, err
	}
	out := []Keyed{}
	for _, e := range c.entries {
		if e.key != "" && strings.HasPrefix(e.key, prefix) && e.key > after {
			out = append(out, Keyed{e.key, e.seq})
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Key < out[j].Key })
	if int64(len(out)) > limit {
		out = out[:limit]
	}
	return out, nil
}

// @@lg_balance returns the sum of an account's own lines in entries 1 to asOf.
func (c *Client) @@lg_balance(«account string, asOf int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(account); err != nil {
		return 0, err
	}
	if err := c.checkAsOf(asOf); err != nil {
		return 0, err
	}
	if _, err := c.account(account); err != nil {
		return 0, err
	}
	return c.sum(asOf, func(x string) bool { return x == account }), nil
}

// @@lg_rollup returns the sum over an account and every account below it in entries 1 to asOf.
func (c *Client) @@lg_rollup(«account string, asOf int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(account); err != nil {
		return 0, err
	}
	if err := c.checkAsOf(asOf); err != nil {
		return 0, err
	}
	if _, err := c.account(account); err != nil {
		return 0, err
	}
	return c.sum(asOf, func(x string) bool { return x == account || strings.HasPrefix(x, account+":") }), nil
}

// @@lg_register returns an account's own lines after sequence number after.
func (c *Client) @@lg_register(«account string, after int64, limit int64») ([]Hit, error) {
	c.calls++
	defer c.done()
	if err := checkAccount(account); err != nil {
		return nil, err
	}
	if err := checkLimit(limit); err != nil {
		return nil, err
	}
	if _, err := c.account(account); err != nil {
		return nil, err
	}
	out := []Hit{}
	for _, e := range c.entries {
		for _, l := range e.lines {
			if int64(len(out)) < limit && e.seq > after && l.Account == account {
				out = append(out, Hit{e.seq, l.Amount})
			}
		}
	}
	return out, nil
}

// @@lg_close_period closes a period.
func (c *Client) @@lg_close_period(«period int64») error {
	c.calls++
	defer c.done()
	if err := checkPeriod(period); err != nil {
		return err
	}
	if c.periods[period] {
		return fail(ErrConflict, "period %d is already closed", period)
	}
	c.periods[period] = true
	return nil
}

// @@lg_reopen_period reopens a closed period.
func (c *Client) @@lg_reopen_period(«period int64») error {
	c.calls++
	defer c.done()
	if err := checkPeriod(period); err != nil {
		return err
	}
	if !c.periods[period] {
		return fail(ErrConflict, "period %d is open", period)
	}
	delete(c.periods, period)
	return nil
}

// @@lg_period_closed reports whether a period is closed.
func (c *Client) @@lg_period_closed(«period int64») (bool, error) {
	c.calls++
	defer c.done()
	if err := checkPeriod(period); err != nil {
		return false, err
	}
	return c.periods[period], nil
}

// @@lg_closed_periods returns the closed periods after after, ascending, paged.
func (c *Client) @@lg_closed_periods(«after int64, limit int64») ([]int64, error) {
	c.calls++
	defer c.done()
	if err := checkLimit(limit); err != nil {
		return nil, err
	}
	out := []int64{}
	for _, p := range sortedKeys(c.periods) {
		if int64(len(out)) < limit && p > after {
			out = append(out, p)
		}
	}
	return out, nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	c := parse(string(text))
	c.save = stateFile
	return c
}
