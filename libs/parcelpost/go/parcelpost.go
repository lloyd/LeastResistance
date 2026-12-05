// Package parcelpost is a shipping service with a tracking state machine. See parcelpost.md.
package parcelpost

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
	fixtureFile = "parcelpost_fixture.txt"
	stateFile   = "parcelpost_state.txt"
	maxAmount   = int64(1000000000)
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid      = errors.New("invalid")
	ErrNotFound     = errors.New("not_found")
	ErrConflict     = errors.New("conflict")
	ErrDenied       = errors.New("denied")
	ErrBadAddress   = errors.New("bad_address")
	ErrUnavailable  = errors.New("unavailable")
	ErrExpired      = errors.New("expired")
	ErrInsufficient = errors.New("insufficient")
	ErrRetryable    = errors.New("retryable")
	ErrIllegal      = errors.New("illegal")
)

var (
	accountRe  = regexp.MustCompile(`^[a-z0-9_]{1,16}$`)
	carrierRe  = regexp.MustCompile(`^[a-z]{1,16}$`)
	cityRe     = regexp.MustCompile(`^[a-z]{1,20}$`)
	digitsRe   = regexp.MustCompile(`^[0-9]*$`)
	trackingRe = regexp.MustCompile(`^([A-Z]{1,16})([0-9]{6,9})$`)
	idRe       = regexp.MustCompile(`^[1-9][0-9]{0,8}$`)
	statuses   = []string{"created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"}
	scans      = map[[2]string]string{
		{"accept", "labeled"}:           "in_transit",
		{"arrive", "in_transit"}:        "in_transit",
		{"depart", "in_transit"}:        "in_transit",
		{"out", "in_transit"}:           "out_for_delivery",
		{"miss", "out_for_delivery"}:    "in_transit",
		{"deliver", "out_for_delivery"}: "delivered",
		{"lose", "in_transit"}:          "lost",
	}
)

// Pair is two strings: a route's from and to, a carrier and service, or an
// event's code and place.
type Pair struct {
	First  string
	Second string
}

// Entry is one ledger entry.
type Entry struct {
	Amount int64
	Memo   string
}

type rateKey struct {
	carrier, service string
	zone             int64
}

type failKey struct {
	op, account string
	n           int64
}

type triesKey struct {
	op, account string
}

type accountRec struct {
	balance int64
	status  string
	ledger  []Entry
}

type addressRec struct {
	account, country, postal, city string
}

type parcelRec struct {
	account, status  string
	weight           int64
	size             [3]int64
	from, to, origin int64
	prev, reason     string
	events           []Pair
}

type labelRec struct {
	parcel           int64
	carrier, service string
	price            int64
	status           string
}

type pickupRec struct {
	account string
	address int64
	day     int64
	status  string
	members []int64
}

type quoteRec struct {
	parcel           int64
	carrier, service string
	price, made      int64
	weight           int64
}

// Client is a connection to the store.
type Client struct {
	save      string
	calls     int64
	ttl, seq  int64
	qseq      int64
	countries map[string][2]int64
	carriers  map[string]bool
	rates     map[rateKey][2]int64
	fails     map[failKey]bool
	tries     map[triesKey]int64
	accounts  map[string]*accountRec
	addresses map[int64]*addressRec
	parcels   map[int64]*parcelRec
	labels    map[int64]*labelRec
	pickups   map[int64]*pickupRec
	quotes    map[int64]*quoteRec
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func num(s string) int64 {
	if s == "-" || s == "" {
		return 0
	}
	return atoi(s[1:])
}

func ref(letter string, n int64) string {
	if n == 0 {
		return "-"
	}
	return fmt.Sprintf("%s%d", letter, n)
}

func newClient(text, save string) *Client {
	c := &Client{save: save, ttl: 5, countries: map[string][2]int64{}, carriers: map[string]bool{},
		rates: map[rateKey][2]int64{}, fails: map[failKey]bool{}, tries: map[triesKey]int64{},
		accounts: map[string]*accountRec{}, addresses: map[int64]*addressRec{}, parcels: map[int64]*parcelRec{},
		labels: map[int64]*labelRec{}, pickups: map[int64]*pickupRec{}, quotes: map[int64]*quoteRec{}}
	var account *accountRec
	var p *parcelRec
	var k *pickupRec
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		switch f[0] {
		case "ttl":
			c.ttl = atoi(f[1])
		case "seq":
			c.seq = atoi(f[1])
		case "country":
			c.countries[f[1]] = [2]int64{atoi(f[2]), atoi(f[3])}
		case "carrier":
			c.carriers[f[1]] = f[2] == "up"
		case "rate":
			c.rates[rateKey{f[1], f[2], atoi(f[3])}] = [2]int64{atoi(f[4]), atoi(f[5])}
		case "fail":
			c.fails[failKey{f[1], f[2], atoi(f[3])}] = true
		case "tries":
			c.tries[triesKey{f[1], f[2]}] = atoi(f[3])
		case "account":
			account = &accountRec{balance: atoi(f[2]), status: f[3], ledger: []Entry{}}
			c.accounts[f[1]] = account
		case "ledger":
			account.ledger = append(account.ledger, Entry{atoi(f[1]), f[2]})
		case "address":
			c.addresses[num(f[1])] = &addressRec{f[2], f[3], f[4], f[5]}
		case "parcel":
			p = &parcelRec{account: f[2], status: f[3], weight: atoi(f[4]), size: [3]int64{atoi(f[5]), atoi(f[6]), atoi(f[7])},
				from: num(f[8]), to: num(f[9]), origin: num(f[10]), prev: f[11], reason: f[12]}
			c.parcels[num(f[1])] = p
		case "event":
			p.events = append(p.events, Pair{f[1], f[2]})
		case "label":
			c.labels[num(f[1])] = &labelRec{num(f[2]), f[3], f[4], atoi(f[5]), f[6]}
		case "pickup":
			k = &pickupRec{account: f[2], address: num(f[3]), day: atoi(f[4]), status: f[5], members: []int64{}}
			c.pickups[num(f[1])] = k
		case "member":
			k.members = append(k.members, num(f[1]))
		}
	}
	return c
}

func sortedIDs[V any](m map[int64]V) []int64 {
	ids := make([]int64, 0, len(m))
	for n := range m {
		ids = append(ids, n)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return ids
}

func sortedNames[V any](m map[string]V) []string {
	names := make([]string, 0, len(m))
	for n := range m {
		names = append(names, n)
	}
	sort.Strings(names)
	return names
}

func (c *Client) dump() string {
	var b strings.Builder
	fmt.Fprintf(&b, "ttl %d\nseq %d\n", c.ttl, c.seq)
	for _, cc := range sortedNames(c.countries) {
		fmt.Fprintf(&b, "country %s %d %d\n", cc, c.countries[cc][0], c.countries[cc][1])
	}
	for _, n := range sortedNames(c.carriers) {
		state := "down"
		if c.carriers[n] {
			state = "up"
		}
		fmt.Fprintf(&b, "carrier %s %s\n", n, state)
	}
	rates := make([]rateKey, 0, len(c.rates))
	for k := range c.rates {
		rates = append(rates, k)
	}
	sort.Slice(rates, func(i, j int) bool {
		a, z := rates[i], rates[j]
		if a.carrier != z.carrier {
			return a.carrier < z.carrier
		}
		if a.service != z.service {
			return a.service < z.service
		}
		return a.zone < z.zone
	})
	for _, k := range rates {
		fmt.Fprintf(&b, "rate %s %s %d %d %d\n", k.carrier, k.service, k.zone, c.rates[k][0], c.rates[k][1])
	}
	fails := make([]failKey, 0, len(c.fails))
	for k := range c.fails {
		fails = append(fails, k)
	}
	sort.Slice(fails, func(i, j int) bool {
		a, z := fails[i], fails[j]
		if a.op != z.op {
			return a.op < z.op
		}
		if a.account != z.account {
			return a.account < z.account
		}
		return a.n < z.n
	})
	for _, k := range fails {
		fmt.Fprintf(&b, "fail %s %s %d\n", k.op, k.account, k.n)
	}
	tries := make([]triesKey, 0, len(c.tries))
	for k := range c.tries {
		tries = append(tries, k)
	}
	sort.Slice(tries, func(i, j int) bool {
		if tries[i].op != tries[j].op {
			return tries[i].op < tries[j].op
		}
		return tries[i].account < tries[j].account
	})
	for _, k := range tries {
		fmt.Fprintf(&b, "tries %s %s %d\n", k.op, k.account, c.tries[k])
	}
	for _, n := range sortedNames(c.accounts) {
		a := c.accounts[n]
		fmt.Fprintf(&b, "account %s %d %s\n", n, a.balance, a.status)
		for _, e := range a.ledger {
			fmt.Fprintf(&b, "ledger %d %s\n", e.Amount, e.Memo)
		}
	}
	for _, n := range sortedIDs(c.addresses) {
		a := c.addresses[n]
		fmt.Fprintf(&b, "address A%d %s %s %s %s\n", n, a.account, a.country, a.postal, a.city)
	}
	for _, n := range sortedIDs(c.parcels) {
		p := c.parcels[n]
		fmt.Fprintf(&b, "parcel P%d %s %s %d %d %d %d %s %s %s %s %s\n", n, p.account, p.status, p.weight,
			p.size[0], p.size[1], p.size[2], ref("A", p.from), ref("A", p.to), ref("P", p.origin), p.prev, p.reason)
		for _, e := range p.events {
			fmt.Fprintf(&b, "event %s %s\n", e.First, e.Second)
		}
	}
	for _, n := range sortedIDs(c.labels) {
		l := c.labels[n]
		fmt.Fprintf(&b, "label L%d P%d %s %s %d %s\n", n, l.parcel, l.carrier, l.service, l.price, l.status)
	}
	for _, n := range sortedIDs(c.pickups) {
		k := c.pickups[n]
		fmt.Fprintf(&b, "pickup K%d %s A%d %d %s\n", n, k.account, k.address, k.day, k.status)
		for _, m := range k.members {
			fmt.Fprintf(&b, "member P%d\n", m)
		}
	}
	return b.String()
}

func (c *Client) begin() {
	c.calls++
}

func (c *Client) done() {
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func checkName(s string) error {
	if !accountRe.MatchString(s) {
		return fail(ErrInvalid, "bad name %q", s)
	}
	return nil
}

func checkCarrier(s string) error {
	if !carrierRe.MatchString(s) {
		return fail(ErrInvalid, "bad name %q", s)
	}
	return nil
}

func parseID(s string, letter byte) (int64, error) {
	if len(s) < 2 || s[0] != letter || !idRe.MatchString(s[1:]) {
		return 0, fail(ErrInvalid, "bad identifier %q", s)
	}
	return atoi(s[1:]), nil
}

func checkInt(v, lo, hi int64) error {
	if v < lo || v > hi {
		return fail(ErrInvalid, "bad number %d", v)
	}
	return nil
}

const noLimit = int64(1) << 62

func checkStatus(s string) error {
	if s == "" {
		return nil
	}
	for _, x := range statuses {
		if x == s {
			return nil
		}
	}
	return fail(ErrInvalid, "bad status %q", s)
}

func checkSize(weight, length, width, height int64) error {
	if err := checkInt(weight, 1, 70000); err != nil {
		return err
	}
	for _, side := range []int64{length, width, height} {
		if err := checkInt(side, 1, 200); err != nil {
			return err
		}
	}
	return nil
}

func firstErr(errs ...error) error {
	for _, err := range errs {
		if err != nil {
			return err
		}
	}
	return nil
}

func page[T any](items []T, offset, limit int64) []T {
	out := []T{}
	for i := offset; i < int64(len(items)) && i < offset+limit; i++ {
		out = append(out, items[i])
	}
	return out
}

func (c *Client) account(name string) (*accountRec, error) {
	a, ok := c.accounts[name]
	if !ok {
		return nil, fail(ErrNotFound, "no account %s", name)
	}
	return a, nil
}

func (c *Client) openAccount(name string) (*accountRec, error) {
	a, err := c.account(name)
	if err != nil {
		return nil, err
	}
	if a.status == "closed" {
		return nil, fail(ErrDenied, "account %s is closed", name)
	}
	return a, nil
}

func lookup[V any](m map[int64]V, n int64, what string) (V, error) {
	v, ok := m[n]
	if !ok {
		return v, fail(ErrNotFound, "no %s %d", what, n)
	}
	return v, nil
}

func (c *Client) parcelByID(s string) (*parcelRec, int64, error) {
	n, err := parseID(s, 'P')
	if err != nil {
		return nil, 0, err
	}
	p, err := lookup(c.parcels, n, "parcel")
	return p, n, err
}

func (c *Client) labelByID(s string) (*labelRec, error) {
	n, err := parseID(s, 'L')
	if err != nil {
		return nil, err
	}
	return lookup(c.labels, n, "label")
}

func (c *Client) pickupByID(s string) (*pickupRec, error) {
	n, err := parseID(s, 'K')
	if err != nil {
		return nil, err
	}
	return lookup(c.pickups, n, "pickup")
}

func billable(p *parcelRec) int64 {
	return max(p.weight, (p.size[0]*p.size[1]*p.size[2]+4)/5)
}

func (c *Client) expired(q *quoteRec) bool {
	return c.calls-q.made > c.ttl || billable(c.parcels[q.parcel]) != q.weight
}

func (c *Client) quoteByID(s string) (*quoteRec, error) {
	n, err := parseID(s, 'Q')
	if err != nil {
		return nil, err
	}
	q, err := lookup(c.quotes, n, "quote")
	if err != nil {
		return nil, err
	}
	if c.expired(q) {
		return nil, fail(ErrExpired, "quote %s expired", s)
	}
	return q, nil
}

func (c *Client) zone(n int64) int64 {
	return c.countries[c.addresses[n].country][1]
}

func (c *Client) validate(country, postal, city string) (int64, error) {
	entry, ok := c.countries[country]
	if !ok {
		return 0, fail(ErrBadAddress, "unknown country %q", country)
	}
	if int64(len(postal)) != entry[0] || !digitsRe.MatchString(postal) {
		return 0, fail(ErrBadAddress, "bad postal code %q", postal)
	}
	if !cityRe.MatchString(city) {
		return 0, fail(ErrBadAddress, "bad city %q", city)
	}
	return entry[1], nil
}

func (c *Client) attempt(op, account string) error {
	key := triesKey{op, account}
	c.tries[key]++
	if c.fails[failKey{op, account, c.tries[key]}] {
		return fail(ErrRetryable, "%s attempt %d for %s failed", op, c.tries[key], account)
	}
	return nil
}

func (c *Client) openPickupOf(p int64) int64 {
	for _, n := range sortedIDs(c.pickups) {
		k := c.pickups[n]
		if k.status != "open" {
			continue
		}
		for _, m := range k.members {
			if m == p {
				return n
			}
		}
	}
	return 0
}

func (c *Client) newID() int64 {
	c.seq++
	return c.seq
}

func (c *Client) liveLabelOf(p int64) int64 {
	for _, n := range sortedIDs(c.labels) {
		if c.labels[n].parcel == p && c.labels[n].status == "active" {
			return n
		}
	}
	return 0
}

func ids[V any](m map[int64]V, letter string, keep func(V) bool) []string {
	out := []string{}
	for _, n := range sortedIDs(m) {
		if keep(m[n]) {
			out = append(out, fmt.Sprintf("%s%d", letter, n))
		}
	}
	return out
}

// @@pp_open_account creates an account.
func (c *Client) @@pp_open_account(«account string») error {
	c.begin()
	defer c.done()
	if err := checkName(account); err != nil {
		return err
	}
	if _, ok := c.accounts[account]; ok {
		return fail(ErrConflict, "account %s exists", account)
	}
	c.accounts[account] = &accountRec{status: "open", ledger: []Entry{}}
	return nil
}

// @@pp_close_account closes an account whose balance is 0.
func (c *Client) @@pp_close_account(«account string») error {
	c.begin()
	defer c.done()
	if err := checkName(account); err != nil {
		return err
	}
	a, err := c.account(account)
	if err != nil {
		return err
	}
	if a.status == "closed" {
		return fail(ErrConflict, "account %s is closed", account)
	}
	if a.balance != 0 {
		return fail(ErrConflict, "account %s has funds", account)
	}
	a.status = "closed"
	return nil
}

// @@pp_balance returns the account's balance.
func (c *Client) @@pp_balance(«account string») (int64, error) {
	c.begin()
	defer c.done()
	if err := checkName(account); err != nil {
		return 0, err
	}
	a, err := c.account(account)
	if err != nil {
		return 0, err
	}
	return a.balance, nil
}

// @@pp_account_status returns "open" or "closed".
func (c *Client) @@pp_account_status(«account string») (string, error) {
	c.begin()
	defer c.done()
	if err := checkName(account); err != nil {
		return "", err
	}
	a, err := c.account(account)
	if err != nil {
		return "", err
	}
	return a.status, nil
}

// @@pp_deposit adds funds and returns the new balance.
func (c *Client) @@pp_deposit(«account string, amount int64») (int64, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkInt(amount, 1, maxAmount)); err != nil {
		return 0, err
	}
	a, err := c.openAccount(account)
	if err != nil {
		return 0, err
	}
	a.balance += amount
	a.ledger = append(a.ledger, Entry{amount, "deposit"})
	return a.balance, nil
}

// @@pp_withdraw takes funds and returns the new balance.
func (c *Client) @@pp_withdraw(«account string, amount int64») (int64, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkInt(amount, 1, maxAmount)); err != nil {
		return 0, err
	}
	a, err := c.openAccount(account)
	if err != nil {
		return 0, err
	}
	if a.balance < amount {
		return 0, fail(ErrInsufficient, "account %s has %d", account, a.balance)
	}
	a.balance -= amount
	a.ledger = append(a.ledger, Entry{-amount, "withdraw"})
	return a.balance, nil
}

// @@pp_list_accounts returns up to limit account names after `after`, ascending.
func (c *Client) @@pp_list_accounts(«after string, limit int64») ([]string, error) {
	c.begin()
	defer c.done()
	if err := checkInt(limit, 1, 50); err != nil {
		return nil, err
	}
	out := []string{}
	for _, n := range sortedNames(c.accounts) {
		if n > after && int64(len(out)) < limit {
			out = append(out, n)
		}
	}
	return out, nil
}

// @@pp_ledger returns up to limit ledger entries from offset.
func (c *Client) @@pp_ledger(«account string, offset int64, limit int64») ([]Entry, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkInt(offset, 0, noLimit), checkInt(limit, 1, 50)); err != nil {
		return nil, err
	}
	a, err := c.account(account)
	if err != nil {
		return nil, err
	}
	return page(a.ledger, offset, limit), nil
}

// @@pp_ledger_size returns the number of ledger entries.
func (c *Client) @@pp_ledger_size(«account string») (int64, error) {
	c.begin()
	defer c.done()
	if err := checkName(account); err != nil {
		return 0, err
	}
	a, err := c.account(account)
	if err != nil {
		return 0, err
	}
	return int64(len(a.ledger)), nil
}

// @@pp_add_address validates and saves an address; it returns its identifier.
func (c *Client) @@pp_add_address(«account string, country string, postal string, city string») (string, error) {
	c.begin()
	defer c.done()
	if err := checkName(account); err != nil {
		return "", err
	}
	if _, err := c.openAccount(account); err != nil {
		return "", err
	}
	if _, err := c.validate(country, postal, city); err != nil {
		return "", err
	}
	n := c.newID()
	c.addresses[n] = &addressRec{account, country, postal, city}
	return fmt.Sprintf("A%d", n), nil
}

// @@pp_check_address validates an address and returns its country's zone.
func (c *Client) @@pp_check_address(«country string, postal string, city string») (int64, error) {
	c.begin()
	defer c.done()
	return c.validate(country, postal, city)
}

// @@pp_address_zone returns the zone of the address's country.
func (c *Client) @@pp_address_zone(«address string») (int64, error) {
	c.begin()
	defer c.done()
	n, err := parseID(address, 'A')
	if err != nil {
		return 0, err
	}
	if _, err := lookup(c.addresses, n, "address"); err != nil {
		return 0, err
	}
	return c.zone(n), nil
}

// @@pp_address_owner returns the account the address belongs to.
func (c *Client) @@pp_address_owner(«address string») (string, error) {
	c.begin()
	defer c.done()
	n, err := parseID(address, 'A')
	if err != nil {
		return "", err
	}
	a, err := lookup(c.addresses, n, "address")
	if err != nil {
		return "", err
	}
	return a.account, nil
}

// @@pp_list_addresses returns up to limit of the account's addresses from offset.
func (c *Client) @@pp_list_addresses(«account string, offset int64, limit int64») ([]string, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkInt(offset, 0, noLimit), checkInt(limit, 1, 50)); err != nil {
		return nil, err
	}
	if _, err := c.account(account); err != nil {
		return nil, err
	}
	all := ids(c.addresses, "A", func(a *addressRec) bool { return a.account == account })
	return page(all, offset, limit), nil
}

// @@pp_remove_address deletes an unused address.
func (c *Client) @@pp_remove_address(«address string») error {
	c.begin()
	defer c.done()
	n, err := parseID(address, 'A')
	if err != nil {
		return err
	}
	if _, err := lookup(c.addresses, n, "address"); err != nil {
		return err
	}
	for _, p := range c.parcels {
		if p.status != "cancelled" && (p.from == n || p.to == n) {
			return fail(ErrConflict, "address %s is in use", address)
		}
	}
	for _, k := range c.pickups {
		if k.status == "open" && k.address == n {
			return fail(ErrConflict, "address %s has a pickup", address)
		}
	}
	delete(c.addresses, n)
	return nil
}

// @@pp_create_parcel creates a parcel and returns its identifier.
func (c *Client) @@pp_create_parcel(«account string, weight int64, length int64, width int64, height int64») (string, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkSize(weight, length, width, height)); err != nil {
		return "", err
	}
	if _, err := c.openAccount(account); err != nil {
		return "", err
	}
	n := c.newID()
	c.parcels[n] = &parcelRec{account: account, status: "created", weight: weight, size: [3]int64{length, width, height},
		prev: "-", reason: "-", events: []Pair{{"create", "-"}}}
	return fmt.Sprintf("P%d", n), nil
}

// @@pp_set_route sets or replaces the parcel's route.
func (c *Client) @@pp_set_route(«parcel string, from string, to string») error {
	c.begin()
	defer c.done()
	n, err1 := parseID(parcel, 'P')
	a, err2 := parseID(from, 'A')
	b, err3 := parseID(to, 'A')
	if err := firstErr(err1, err2, err3); err != nil {
		return err
	}
	p, err1 := lookup(c.parcels, n, "parcel")
	src, err2 := lookup(c.addresses, a, "address")
	dst, err3 := lookup(c.addresses, b, "address")
	if err := firstErr(err1, err2, err3); err != nil {
		return err
	}
	if p.status != "created" {
		return fail(ErrConflict, "parcel %s is %s", parcel, p.status)
	}
	if src.account != p.account || dst.account != p.account {
		return fail(ErrDenied, "address of another account")
	}
	if a == b {
		return fail(ErrBadAddress, "route starts where it ends")
	}
	p.from, p.to = a, b
	return nil
}

// @@pp_parcel_status returns the parcel's status.
func (c *Client) @@pp_parcel_status(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	return p.status, nil
}

// @@pp_parcel_owner returns the account the parcel belongs to.
func (c *Client) @@pp_parcel_owner(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	return p.account, nil
}

// @@pp_parcel_route returns the parcel's route, from and to.
func (c *Client) @@pp_parcel_route(«parcel string») (Pair, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return Pair{}, err
	}
	if p.from == 0 {
		return Pair{}, fail(ErrConflict, "parcel %s has no route", parcel)
	}
	return Pair{fmt.Sprintf("A%d", p.from), fmt.Sprintf("A%d", p.to)}, nil
}

// @@pp_parcel_weight returns the parcel's weight.
func (c *Client) @@pp_parcel_weight(«parcel string») (int64, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return 0, err
	}
	return p.weight, nil
}

// @@pp_billable_weight returns the parcel's billable weight.
func (c *Client) @@pp_billable_weight(«parcel string») (int64, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return 0, err
	}
	return billable(p), nil
}

// @@pp_resize_parcel replaces the parcel's weight and sides.
func (c *Client) @@pp_resize_parcel(«parcel string, weight int64, length int64, width int64, height int64») error {
	c.begin()
	defer c.done()
	n, err := parseID(parcel, 'P')
	if err := firstErr(err, checkSize(weight, length, width, height)); err != nil {
		return err
	}
	p, err := lookup(c.parcels, n, "parcel")
	if err != nil {
		return err
	}
	if p.status != "created" {
		return fail(ErrConflict, "parcel %s is %s", parcel, p.status)
	}
	p.weight, p.size = weight, [3]int64{length, width, height}
	return nil
}

// @@pp_cancel_parcel cancels a parcel that has no label.
func (c *Client) @@pp_cancel_parcel(«parcel string») error {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return err
	}
	if p.status != "created" {
		return fail(ErrConflict, "parcel %s is %s", parcel, p.status)
	}
	p.status = "cancelled"
	p.events = append(p.events, Pair{"cancel", "-"})
	return nil
}

func (c *Client) accountParcels(account, status string) []string {
	return ids(c.parcels, "P", func(p *parcelRec) bool { return p.account == account && (status == "" || p.status == status) })
}

// @@pp_list_parcels returns up to limit of the account's parcels with the status, from offset.
func (c *Client) @@pp_list_parcels(«account string, status string, offset int64, limit int64») ([]string, error) {
	c.begin()
	defer c.done()
	err := firstErr(checkName(account), checkStatus(status), checkInt(offset, 0, noLimit), checkInt(limit, 1, 50))
	if err != nil {
		return nil, err
	}
	if _, err := c.account(account); err != nil {
		return nil, err
	}
	return page(c.accountParcels(account, status), offset, limit), nil
}

// @@pp_count_parcels returns how many of the account's parcels have the status.
func (c *Client) @@pp_count_parcels(«account string, status string») (int64, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkStatus(status)); err != nil {
		return 0, err
	}
	if _, err := c.account(account); err != nil {
		return 0, err
	}
	return int64(len(c.accountParcels(account, status))), nil
}

// @@pp_parcel_label returns the parcel's active label.
func (c *Client) @@pp_parcel_label(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	l := c.liveLabelOf(n)
	if l == 0 {
		return "", fail(ErrNotFound, "parcel %s has no label", parcel)
	}
	return fmt.Sprintf("L%d", l), nil
}

// @@pp_parcel_pickup returns the open pickup the parcel is on.
func (c *Client) @@pp_parcel_pickup(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	k := c.openPickupOf(n)
	if k == 0 {
		return "", fail(ErrNotFound, "parcel %s is on no pickup", parcel)
	}
	return fmt.Sprintf("K%d", k), nil
}

// @@pp_list_carriers returns every carrier's name, ascending.
func (c *Client) @@pp_list_carriers() ([]string, error) {
	c.begin()
	defer c.done()
	return sortedNames(c.carriers), nil
}

// @@pp_carrier_up reports whether the carrier is up.
func (c *Client) @@pp_carrier_up(«carrier string») (bool, error) {
	c.begin()
	defer c.done()
	if err := checkCarrier(carrier); err != nil {
		return false, err
	}
	up, ok := c.carriers[carrier]
	if !ok {
		return false, fail(ErrNotFound, "no carrier %s", carrier)
	}
	return up, nil
}

// @@pp_list_services returns the carrier's services, ascending.
func (c *Client) @@pp_list_services(«carrier string») ([]string, error) {
	c.begin()
	defer c.done()
	if err := checkCarrier(carrier); err != nil {
		return nil, err
	}
	if _, ok := c.carriers[carrier]; !ok {
		return nil, fail(ErrNotFound, "no carrier %s", carrier)
	}
	seen := map[string]bool{}
	for k := range c.rates {
		if k.carrier == carrier {
			seen[k.service] = true
		}
	}
	return sortedNames(seen), nil
}

// @@pp_get_quote makes a quote and returns its identifier.
func (c *Client) @@pp_get_quote(«parcel string, carrier string, service string») (string, error) {
	c.begin()
	defer c.done()
	n, err := parseID(parcel, 'P')
	if err := firstErr(err, checkCarrier(carrier), checkCarrier(service)); err != nil {
		return "", err
	}
	p, err := lookup(c.parcels, n, "parcel")
	if err != nil {
		return "", err
	}
	up, ok := c.carriers[carrier]
	if !ok {
		return "", fail(ErrNotFound, "no carrier %s", carrier)
	}
	if p.status != "created" {
		return "", fail(ErrConflict, "parcel %s is %s", parcel, p.status)
	}
	if p.from == 0 {
		return "", fail(ErrConflict, "parcel %s has no route", parcel)
	}
	if !up {
		return "", fail(ErrUnavailable, "carrier %s is down", carrier)
	}
	zone := c.zone(p.from) - c.zone(p.to)
	if zone < 0 {
		zone = -zone
	}
	zone++
	rate, ok := c.rates[rateKey{carrier, service, zone}]
	if !ok {
		return "", fail(ErrNotFound, "no %s %s rate for zone %d", carrier, service, zone)
	}
	weight := billable(p)
	c.qseq++
	c.quotes[c.qseq] = &quoteRec{parcel: n, carrier: carrier, service: service, price: rate[0] + rate[1]*((weight+999)/1000),
		made: c.calls, weight: weight}
	return fmt.Sprintf("Q%d", c.qseq), nil
}

// @@pp_quote_price returns the quoted price.
func (c *Client) @@pp_quote_price(«quote string») (int64, error) {
	c.begin()
	defer c.done()
	q, err := c.quoteByID(quote)
	if err != nil {
		return 0, err
	}
	return q.price, nil
}

// @@pp_quote_left returns how many more calls may use the quote after this one.
func (c *Client) @@pp_quote_left(«quote string») (int64, error) {
	c.begin()
	defer c.done()
	q, err := c.quoteByID(quote)
	if err != nil {
		return 0, err
	}
	return c.ttl - (c.calls - q.made), nil
}

// @@pp_quote_parcel returns the quote's parcel.
func (c *Client) @@pp_quote_parcel(«quote string») (string, error) {
	c.begin()
	defer c.done()
	q, err := c.quoteByID(quote)
	if err != nil {
		return "", err
	}
	return fmt.Sprintf("P%d", q.parcel), nil
}

// @@pp_quote_service returns the quote's carrier and service.
func (c *Client) @@pp_quote_service(«quote string») (Pair, error) {
	c.begin()
	defer c.done()
	q, err := c.quoteByID(quote)
	if err != nil {
		return Pair{}, err
	}
	return Pair{q.carrier, q.service}, nil
}

// @@pp_list_quotes returns the parcel's unexpired quotes, oldest first.
func (c *Client) @@pp_list_quotes(«parcel string») ([]string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.parcelByID(parcel)
	if err != nil {
		return nil, err
	}
	return ids(c.quotes, "Q", func(q *quoteRec) bool { return q.parcel == n && !c.expired(q) }), nil
}

// @@pp_buy_label buys a label with the quote and returns its identifier.
func (c *Client) @@pp_buy_label(«quote string») (string, error) {
	c.begin()
	defer c.done()
	q, err := c.quoteByID(quote)
	if err != nil {
		return "", err
	}
	p := c.parcels[q.parcel]
	if p.status != "created" {
		return "", fail(ErrConflict, "parcel P%d is %s", q.parcel, p.status)
	}
	if !c.carriers[q.carrier] {
		return "", fail(ErrUnavailable, "carrier %s is down", q.carrier)
	}
	a := c.accounts[p.account]
	if a.balance < q.price {
		return "", fail(ErrInsufficient, "account %s has %d", p.account, a.balance)
	}
	if err := c.attempt("label", p.account); err != nil {
		return "", err
	}
	n := c.newID()
	c.labels[n] = &labelRec{q.parcel, q.carrier, q.service, q.price, "active"}
	a.balance -= q.price
	a.ledger = append(a.ledger, Entry{-q.price, fmt.Sprintf("L%d", n)})
	p.status = "labeled"
	p.events = append(p.events, Pair{"label", "-"})
	return fmt.Sprintf("L%d", n), nil
}

// @@pp_label_price returns the price paid for the label.
func (c *Client) @@pp_label_price(«label string») (int64, error) {
	c.begin()
	defer c.done()
	l, err := c.labelByID(label)
	if err != nil {
		return 0, err
	}
	return l.price, nil
}

// @@pp_label_tracking returns the label's tracking number.
func (c *Client) @@pp_label_tracking(«label string») (string, error) {
	c.begin()
	defer c.done()
	l, err := c.labelByID(label)
	if err != nil {
		return "", err
	}
	return fmt.Sprintf("%s%06d", strings.ToUpper(l.carrier), atoi(label[1:])), nil
}

// @@pp_label_parcel returns the label's parcel.
func (c *Client) @@pp_label_parcel(«label string») (string, error) {
	c.begin()
	defer c.done()
	l, err := c.labelByID(label)
	if err != nil {
		return "", err
	}
	return fmt.Sprintf("P%d", l.parcel), nil
}

// @@pp_label_status returns "active" or "void".
func (c *Client) @@pp_label_status(«label string») (string, error) {
	c.begin()
	defer c.done()
	l, err := c.labelByID(label)
	if err != nil {
		return "", err
	}
	return l.status, nil
}

// @@pp_label_carrier returns the label's carrier and service.
func (c *Client) @@pp_label_carrier(«label string») (Pair, error) {
	c.begin()
	defer c.done()
	l, err := c.labelByID(label)
	if err != nil {
		return Pair{}, err
	}
	return Pair{l.carrier, l.service}, nil
}

// @@pp_void_label voids an unused label and returns the amount refunded.
func (c *Client) @@pp_void_label(«label string») (int64, error) {
	c.begin()
	defer c.done()
	l, err := c.labelByID(label)
	if err != nil {
		return 0, err
	}
	p := c.parcels[l.parcel]
	if l.status == "void" {
		return 0, fail(ErrConflict, "label %s is void", label)
	}
	if p.status != "labeled" {
		return 0, fail(ErrConflict, "parcel P%d is %s", l.parcel, p.status)
	}
	if c.openPickupOf(l.parcel) != 0 {
		return 0, fail(ErrConflict, "parcel P%d is on a pickup", l.parcel)
	}
	if err := c.attempt("void", p.account); err != nil {
		return 0, err
	}
	a := c.accounts[p.account]
	a.balance += l.price
	a.ledger = append(a.ledger, Entry{l.price, label})
	l.status = "void"
	p.status = "created"
	p.events = append(p.events, Pair{"void", "-"})
	return l.price, nil
}

// @@pp_find_tracking returns the parcel whose active label has the tracking number.
func (c *Client) @@pp_find_tracking(«tracking string») (string, error) {
	c.begin()
	defer c.done()
	m := trackingRe.FindStringSubmatch(tracking)
	if m == nil {
		return "", fail(ErrInvalid, "bad tracking number %q", tracking)
	}
	n := atoi(m[2])
	l, ok := c.labels[n]
	if !ok || l.status != "active" || l.carrier != strings.ToLower(m[1]) || fmt.Sprintf("%06d", n) != m[2] {
		return "", fail(ErrNotFound, "no label with tracking number %s", tracking)
	}
	return fmt.Sprintf("P%d", l.parcel), nil
}

// @@pp_list_labels returns every label of the parcel, oldest first.
func (c *Client) @@pp_list_labels(«parcel string») ([]string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.parcelByID(parcel)
	if err != nil {
		return nil, err
	}
	return ids(c.labels, "L", func(l *labelRec) bool { return l.parcel == n }), nil
}

// @@pp_create_pickup creates an open pickup and returns its identifier.
func (c *Client) @@pp_create_pickup(«account string, address string, day int64») (string, error) {
	c.begin()
	defer c.done()
	n, err := parseID(address, 'A')
	if err := firstErr(checkName(account), err, checkInt(day, 1, 366)); err != nil {
		return "", err
	}
	a, err1 := c.account(account)
	ad, err2 := lookup(c.addresses, n, "address")
	if err := firstErr(err1, err2); err != nil {
		return "", err
	}
	if a.status == "closed" {
		return "", fail(ErrDenied, "account %s is closed", account)
	}
	if ad.account != account {
		return "", fail(ErrDenied, "address %s belongs to another account", address)
	}
	for _, k := range c.pickups {
		if k.status == "open" && k.address == n && k.day == day {
			return "", fail(ErrConflict, "a pickup at %s on day %d exists", address, day)
		}
	}
	k := c.newID()
	c.pickups[k] = &pickupRec{account: account, address: n, day: day, status: "open", members: []int64{}}
	return fmt.Sprintf("K%d", k), nil
}

// @@pp_pickup_add adds the parcel to the pickup.
func (c *Client) @@pp_pickup_add(«pickup string, parcel string») error {
	c.begin()
	defer c.done()
	k, err1 := parseID(pickup, 'K')
	n, err2 := parseID(parcel, 'P')
	if err := firstErr(err1, err2); err != nil {
		return err
	}
	pk, err1 := lookup(c.pickups, k, "pickup")
	p, err2 := lookup(c.parcels, n, "parcel")
	if err := firstErr(err1, err2); err != nil {
		return err
	}
	if pk.status != "open" {
		return fail(ErrConflict, "pickup %s is %s", pickup, pk.status)
	}
	if p.account != pk.account {
		return fail(ErrDenied, "parcel %s belongs to another account", parcel)
	}
	if p.status != "labeled" {
		return fail(ErrConflict, "parcel %s is %s", parcel, p.status)
	}
	if c.openPickupOf(n) != 0 {
		return fail(ErrConflict, "parcel %s is on a pickup", parcel)
	}
	if p.from != pk.address {
		return fail(ErrConflict, "parcel %s does not start at the pickup", parcel)
	}
	pk.members = append(pk.members, n)
	return nil
}

// @@pp_pickup_remove takes the parcel off the pickup.
func (c *Client) @@pp_pickup_remove(«pickup string, parcel string») error {
	c.begin()
	defer c.done()
	k, err1 := parseID(pickup, 'K')
	n, err2 := parseID(parcel, 'P')
	if err := firstErr(err1, err2); err != nil {
		return err
	}
	pk, err1 := lookup(c.pickups, k, "pickup")
	_, err2 = lookup(c.parcels, n, "parcel")
	if err := firstErr(err1, err2); err != nil {
		return err
	}
	if pk.status != "open" {
		return fail(ErrConflict, "pickup %s is %s", pickup, pk.status)
	}
	for i, m := range pk.members {
		if m == n {
			pk.members = append(pk.members[:i], pk.members[i+1:]...)
			return nil
		}
	}
	return fail(ErrConflict, "parcel %s is not on pickup %s", parcel, pickup)
}

// @@pp_pickup_parcels returns the pickup's parcels in the order they were added.
func (c *Client) @@pp_pickup_parcels(«pickup string») ([]string, error) {
	c.begin()
	defer c.done()
	pk, err := c.pickupByID(pickup)
	if err != nil {
		return nil, err
	}
	out := []string{}
	for _, m := range pk.members {
		out = append(out, fmt.Sprintf("P%d", m))
	}
	return out, nil
}

// @@pp_pickup_status returns "open", "done" or "cancelled".
func (c *Client) @@pp_pickup_status(«pickup string») (string, error) {
	c.begin()
	defer c.done()
	pk, err := c.pickupByID(pickup)
	if err != nil {
		return "", err
	}
	return pk.status, nil
}

// @@pp_cancel_pickup cancels an open pickup.
func (c *Client) @@pp_cancel_pickup(«pickup string») error {
	c.begin()
	defer c.done()
	pk, err := c.pickupByID(pickup)
	if err != nil {
		return err
	}
	if pk.status != "open" {
		return fail(ErrConflict, "pickup %s is %s", pickup, pk.status)
	}
	pk.status = "cancelled"
	pk.members = []int64{}
	return nil
}

// @@pp_complete_pickup collects the pickup and returns how many parcels were accepted.
func (c *Client) @@pp_complete_pickup(«pickup string») (int64, error) {
	c.begin()
	defer c.done()
	pk, err := c.pickupByID(pickup)
	if err != nil {
		return 0, err
	}
	if pk.status != "open" {
		return 0, fail(ErrConflict, "pickup %s is %s", pickup, pk.status)
	}
	if len(pk.members) == 0 {
		return 0, fail(ErrConflict, "pickup %s is empty", pickup)
	}
	if err := c.attempt("pickup", pk.account); err != nil {
		return 0, err
	}
	accepted := int64(0)
	for _, n := range pk.members {
		p := c.parcels[n]
		if p.status == "labeled" {
			p.status = "in_transit"
			p.events = append(p.events, Pair{"accept", "pickup"})
			accepted++
		}
	}
	pk.status = "done"
	return accepted, nil
}

// @@pp_list_pickups returns up to limit of the account's pickups from offset.
func (c *Client) @@pp_list_pickups(«account string, offset int64, limit int64») ([]string, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkName(account), checkInt(offset, 0, noLimit), checkInt(limit, 1, 50)); err != nil {
		return nil, err
	}
	if _, err := c.account(account); err != nil {
		return nil, err
	}
	all := ids(c.pickups, "K", func(k *pickupRec) bool { return k.account == account })
	return page(all, offset, limit), nil
}

// @@pp_scan records a scan and returns the parcel's new status.
func (c *Client) @@pp_scan(«parcel string, event string, place string») (string, error) {
	c.begin()
	defer c.done()
	n, err := parseID(parcel, 'P')
	if err != nil {
		return "", err
	}
	known := false
	for k := range scans {
		known = known || k[0] == event
	}
	if !known {
		return "", fail(ErrInvalid, "bad event code %q", event)
	}
	if err := checkName(place); err != nil {
		return "", err
	}
	p, err := lookup(c.parcels, n, "parcel")
	if err != nil {
		return "", err
	}
	to, ok := scans[[2]string{event, p.status}]
	if !ok {
		return "", fail(ErrIllegal, "cannot %s a parcel that is %s", event, p.status)
	}
	p.status = to
	p.events = append(p.events, Pair{event, place})
	return to, nil
}

// @@pp_history returns up to limit of the parcel's events numbered after `after`.
func (c *Client) @@pp_history(«parcel string, after int64, limit int64») ([]Pair, error) {
	c.begin()
	defer c.done()
	n, err := parseID(parcel, 'P')
	if err := firstErr(err, checkInt(after, 0, noLimit), checkInt(limit, 1, 20)); err != nil {
		return nil, err
	}
	p, err := lookup(c.parcels, n, "parcel")
	if err != nil {
		return nil, err
	}
	return page(p.events, after, limit), nil
}

// @@pp_event_count returns the number of events in the parcel's history.
func (c *Client) @@pp_event_count(«parcel string») (int64, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return 0, err
	}
	return int64(len(p.events)), nil
}

// @@pp_hold holds a parcel in transit or out for delivery.
func (c *Client) @@pp_hold(«parcel string, reason string») error {
	c.begin()
	defer c.done()
	n, err := parseID(parcel, 'P')
	if err := firstErr(err, checkName(reason)); err != nil {
		return err
	}
	p, err := lookup(c.parcels, n, "parcel")
	if err != nil {
		return err
	}
	if p.status != "in_transit" && p.status != "out_for_delivery" {
		return fail(ErrIllegal, "cannot hold a parcel that is %s", p.status)
	}
	p.prev, p.reason, p.status = p.status, reason, "held"
	p.events = append(p.events, Pair{"hold", reason})
	return nil
}

// @@pp_release releases a held parcel and returns its restored status.
func (c *Client) @@pp_release(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	if p.status != "held" {
		return "", fail(ErrIllegal, "cannot release a parcel that is %s", p.status)
	}
	p.status, p.prev, p.reason = p.prev, "-", "-"
	p.events = append(p.events, Pair{"release", "-"})
	return p.status, nil
}

// @@pp_hold_reason returns why a held parcel is held.
func (c *Client) @@pp_hold_reason(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	p, _, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	if p.status != "held" {
		return "", fail(ErrConflict, "parcel %s is not held", parcel)
	}
	return p.reason, nil
}

// @@pp_create_return creates a return for a delivered parcel and returns its identifier.
func (c *Client) @@pp_create_return(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	p, n, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	if p.status != "delivered" {
		return "", fail(ErrConflict, "parcel %s is %s", parcel, p.status)
	}
	for _, r := range c.parcels {
		if r.origin == n && r.status != "cancelled" {
			return "", fail(ErrConflict, "parcel %s has a return", parcel)
		}
	}
	r := c.newID()
	c.parcels[r] = &parcelRec{account: p.account, status: "created", weight: p.weight, size: p.size, from: p.to, to: p.from,
		origin: n, prev: "-", reason: "-", events: []Pair{{"create", "-"}}}
	p.events = append(p.events, Pair{"return", fmt.Sprintf("P%d", r)})
	return fmt.Sprintf("P%d", r), nil
}

// @@pp_return_of returns the parcel's latest return.
func (c *Client) @@pp_return_of(«parcel string») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.parcelByID(parcel)
	if err != nil {
		return "", err
	}
	found := ids(c.parcels, "P", func(r *parcelRec) bool { return r.origin == n })
	if len(found) == 0 {
		return "", fail(ErrNotFound, "parcel %s has no return", parcel)
	}
	return found[len(found)-1], nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	return newClient(string(text), stateFile)
}
