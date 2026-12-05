// Package quant does exact integer quantities, a unit registry, registers and series. See quant.md.
package quant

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
	fixtureFile     = "quant_fixture.txt"
	stateFile       = "quant_state.txt"
	amountLimit     = int64(1_000_000_000)
	factorMax       = int64(10_000)
	maxDimensions   = 64
	maxUnits        = 256
	maxReadings     = 10_000
	defaultCapacity = 100
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid      = errors.New("invalid")
	ErrNotFound     = errors.New("not_found")
	ErrConflict     = errors.New("conflict")
	ErrDenied       = errors.New("denied")
	ErrBusy         = errors.New("busy")
	ErrMismatch     = errors.New("mismatch")
	ErrInexact      = errors.New("inexact")
	ErrInsufficient = errors.New("insufficient")
	ErrOverflow     = errors.New("overflow")
	ErrFull         = errors.New("full")
)

var (
	unitRe = regexp.MustCompile(`^[A-Za-z][A-Za-z0-9_]{0,7}$`)
	dimRe  = regexp.MustCompile(`^[a-z]{1,12}$`)
	nameRe = regexp.MustCompile(`^[a-z][a-z0-9_]{0,15}$`)
	textRe = regexp.MustCompile(`^(-?)(0|[1-9][0-9]{0,9}) ([A-Za-z][A-Za-z0-9_]{0,7})$`)
)

var builtinDimensions = map[string]string{"length": "m", "mass": "g", "time": "s", "liquid": "ml"}

var builtinUnits = map[string]unitDef{
	"m": {"length", 1, 1}, "km": {"length", 1000, 1}, "cm": {"length", 1, 100},
	"mm": {"length", 1, 1000}, "in": {"length", 127, 5000}, "ft": {"length", 381, 1250},
	"yd": {"length", 1143, 1250},
	"g":  {"mass", 1, 1}, "kg": {"mass", 1000, 1}, "mg": {"mass", 1, 1000},
	"s": {"time", 1, 1}, "ms": {"time", 1, 1000}, "min": {"time", 60, 1}, "h": {"time", 3600, 1},
	"ml": {"liquid", 1, 1}, "cl": {"liquid", 10, 1}, "l": {"liquid", 1000, 1},
}

// Quantity is an integer amount of a unit. Compare quantities of different units with the client.
type Quantity struct {
	Amount int64
	Unit   string
}

// Factor is a unit's size as Num/Den of its dimension's base unit.
type Factor struct {
	Num int64
	Den int64
}

type unitDef struct {
	dim      string
	num, den int64
}

// Client is a connection to the store.
type Client struct {
	capacity int64
	dims     map[string]string
	units    map[string]unitDef
	regs     map[string]Quantity
	sealed   map[string]bool
	jams     map[string]int64
	series   map[string][]Quantity
	save     string
	calls    int
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func parse(text string) *Client {
	c := &Client{capacity: defaultCapacity, dims: map[string]string{}, units: map[string]unitDef{},
		regs: map[string]Quantity{}, sealed: map[string]bool{}, jams: map[string]int64{}, series: map[string][]Quantity{}}
	for d, b := range builtinDimensions {
		c.dims[d] = b
	}
	for u, def := range builtinUnits {
		c.units[u] = def
	}
	cur := ""
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		switch {
		case f[0] == "capacity" && len(f) >= 2:
			c.capacity = atoi(f[1])
		case f[0] == "dimension" && len(f) >= 3:
			c.dims[f[1]] = f[2]
			c.units[f[2]] = unitDef{f[1], 1, 1}
		case f[0] == "unit" && len(f) >= 5:
			c.units[f[1]] = unitDef{f[2], atoi(f[3]), atoi(f[4])}
		case f[0] == "register" && len(f) >= 4:
			c.regs[f[1]] = Quantity{atoi(f[2]), f[3]}
			if len(f) >= 5 && f[4] == "sealed" {
				c.sealed[f[1]] = true
			}
		case f[0] == "jam" && len(f) >= 3:
			c.jams[f[1]] = atoi(f[2])
		case f[0] == "series" && len(f) >= 2:
			cur = f[1]
			if _, ok := c.series[cur]; !ok {
				c.series[cur] = []Quantity{}
			}
		case f[0] == "reading" && len(f) >= 3 && cur != "":
			c.series[cur] = append(c.series[cur], Quantity{atoi(f[1]), f[2]})
		}
	}
	return c
}

func sortedKeys[V any](m map[string]V) []string {
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	return keys
}

func (c *Client) dump() string {
	var b strings.Builder
	fmt.Fprintf(&b, "capacity %d\n", c.capacity)
	bases := map[string]bool{}
	for _, d := range sortedKeys(c.dims) {
		bases[c.dims[d]] = true
		if _, ok := builtinDimensions[d]; !ok {
			fmt.Fprintf(&b, "dimension %s %s\n", d, c.dims[d])
		}
	}
	for _, u := range sortedKeys(c.units) {
		if _, ok := builtinUnits[u]; ok || bases[u] {
			continue
		}
		d := c.units[u]
		fmt.Fprintf(&b, "unit %s %s %d %d\n", u, d.dim, d.num, d.den)
	}
	for _, r := range sortedKeys(c.regs) {
		q := c.regs[r]
		tail := ""
		if c.sealed[r] {
			tail = " sealed"
		}
		fmt.Fprintf(&b, "register %s %d %s%s\n", r, q.Amount, q.Unit, tail)
	}
	for _, r := range sortedKeys(c.jams) {
		if c.jams[r] > 0 {
			fmt.Fprintf(&b, "jam %s %d\n", r, c.jams[r])
		}
	}
	for _, s := range sortedKeys(c.series) {
		fmt.Fprintf(&b, "series %s\n", s)
		for _, q := range c.series[s] {
			fmt.Fprintf(&b, "reading %d %s\n", q.Amount, q.Unit)
		}
	}
	return b.String()
}

func (c *Client) done() {
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func check(re *regexp.Regexp, s, what string) error {
	if !re.MatchString(s) {
		return fail(ErrInvalid, "bad %s %q", what, s)
	}
	return nil
}

func checkQty(q Quantity) error {
	if err := check(unitRe, q.Unit, "unit"); err != nil {
		return err
	}
	if q.Amount < -amountLimit || q.Amount > amountLimit {
		return fail(ErrInvalid, "bad amount %d", q.Amount)
	}
	return nil
}

func checkMode(mode string) error {
	switch mode {
	case "floor", "ceil", "nearest", "exact":
		return nil
	}
	return fail(ErrInvalid, "bad mode %q", mode)
}

func gcd(a, b int64) int64 {
	for b != 0 {
		a, b = b, a%b
	}
	return a
}

// divRound is n / d rounded by mode, for d > 0.
func divRound(n, d int64, mode string) (int64, error) {
	q, r := n/d, n%d
	if r < 0 {
		q, r = q-1, r+d
	}
	if r == 0 {
		return q, nil
	}
	switch {
	case mode == "exact":
		return 0, fail(ErrInexact, "%d/%d is not whole", n, d)
	case mode == "ceil":
		return q + 1, nil
	case mode == "nearest" && (2*r > d || (2*r == d && q%2 != 0)):
		return q + 1, nil
	}
	return q, nil
}

func bounded(v int64) (int64, error) {
	if v < -amountLimit || v > amountLimit {
		return 0, fail(ErrOverflow, "%d is out of range", v)
	}
	return v, nil
}

func (c *Client) unit(u string) (unitDef, error) {
	d, ok := c.units[u]
	if !ok {
		return d, fail(ErrNotFound, "no unit %s", u)
	}
	return d, nil
}

func (c *Client) dimBase(dimension string) (string, error) {
	if err := check(dimRe, dimension, "dimension"); err != nil {
		return "", err
	}
	b, ok := c.dims[dimension]
	if !ok {
		return "", fail(ErrNotFound, "no dimension %s", dimension)
	}
	return b, nil
}

func (c *Client) reg(name string) (Quantity, error) {
	q, ok := c.regs[name]
	if !ok {
		return q, fail(ErrNotFound, "no register %s", name)
	}
	return q, nil
}

func (c *Client) writable(name string) error {
	if c.sealed[name] {
		return fail(ErrDenied, "register %s is sealed", name)
	}
	if c.jams[name] > 0 {
		c.jams[name]--
		return fail(ErrBusy, "register %s is busy", name)
	}
	return nil
}

// amountIn is q's amount in unit, rounded by mode; the caller checks overflow.
func (c *Client) amountIn(q Quantity, unit, mode string) (int64, error) {
	from, to := c.units[q.Unit], c.units[unit]
	if from.dim != to.dim {
		return 0, fail(ErrMismatch, "%s is %s, %s is %s", q.Unit, from.dim, unit, to.dim)
	}
	return divRound(q.Amount*from.num*to.den, from.den*to.num, mode)
}

func (c *Client) combine(a, b Quantity, sign int64) (Quantity, error) {
	if err := checkQty(a); err != nil {
		return Quantity{}, err
	}
	if err := checkQty(b); err != nil {
		return Quantity{}, err
	}
	for _, u := range []string{a.Unit, b.Unit} {
		if _, err := c.unit(u); err != nil {
			return Quantity{}, err
		}
	}
	v, err := c.amountIn(b, a.Unit, "exact")
	if err != nil {
		return Quantity{}, err
	}
	s, err := bounded(a.Amount + sign*v)
	if err != nil {
		return Quantity{}, err
	}
	return Quantity{s, a.Unit}, nil
}

func (c *Client) shift(name string, q Quantity, sign int64) (Quantity, error) {
	if err := check(nameRe, name, "register name"); err != nil {
		return Quantity{}, err
	}
	if err := checkQty(q); err != nil {
		return Quantity{}, err
	}
	cur, err := c.reg(name)
	if err != nil {
		return Quantity{}, err
	}
	if _, err := c.unit(q.Unit); err != nil {
		return Quantity{}, err
	}
	if err := c.writable(name); err != nil {
		return Quantity{}, err
	}
	v, err := c.amountIn(q, cur.Unit, "exact")
	if err != nil {
		return Quantity{}, err
	}
	v = cur.Amount + sign*v
	if sign < 0 && v < 0 {
		return Quantity{}, fail(ErrInsufficient, "register %s holds %d %s", name, cur.Amount, cur.Unit)
	}
	if _, err := bounded(v); err != nil {
		return Quantity{}, err
	}
	next := Quantity{v, cur.Unit}
	c.regs[name] = next
	return next, nil
}

func (c *Client) seriesOf(series string) ([]Quantity, error) {
	log, ok := c.series[series]
	if !ok {
		return nil, fail(ErrNotFound, "no series %s", series)
	}
	return log, nil
}

// @@qu_dimensions returns all dimension names, ascending.
func (c *Client) @@qu_dimensions() ([]string, error) {
	c.calls++
	defer c.done()
	return sortedKeys(c.dims), nil
}

// @@qu_units returns the names of a dimension's units, ascending.
func (c *Client) @@qu_units(«dimension string») ([]string, error) {
	c.calls++
	defer c.done()
	if _, err := c.dimBase(dimension); err != nil {
		return nil, err
	}
	out := []string{}
	for _, u := range sortedKeys(c.units) {
		if c.units[u].dim == dimension {
			out = append(out, u)
		}
	}
	return out, nil
}

// @@qu_dimension_of returns the name of a unit's dimension.
func (c *Client) @@qu_dimension_of(«unit string») (string, error) {
	c.calls++
	defer c.done()
	if err := check(unitRe, unit, "unit"); err != nil {
		return "", err
	}
	d, err := c.unit(unit)
	return d.dim, err
}

// @@qu_factor returns a unit's factor of its dimension's base unit.
func (c *Client) @@qu_factor(«unit string») (Factor, error) {
	c.calls++
	defer c.done()
	if err := check(unitRe, unit, "unit"); err != nil {
		return Factor{}, err
	}
	d, err := c.unit(unit)
	if err != nil {
		return Factor{}, err
	}
	return Factor{d.num, d.den}, nil
}

// @@qu_base_unit returns the name of a dimension's base unit.
func (c *Client) @@qu_base_unit(«dimension string») (string, error) {
	c.calls++
	defer c.done()
	return c.dimBase(dimension)
}

// @@qu_define_unit defines a unit as num/den of an existing unit.
func (c *Client) @@qu_define_unit(«name string, base string, num int64, den int64») error {
	c.calls++
	defer c.done()
	if err := check(unitRe, name, "unit"); err != nil {
		return err
	}
	if err := check(unitRe, base, "unit"); err != nil {
		return err
	}
	for _, v := range []int64{num, den} {
		if v < 1 || v > factorMax {
			return fail(ErrInvalid, "bad factor part %d", v)
		}
	}
	b, err := c.unit(base)
	if err != nil {
		return err
	}
	if _, ok := c.units[name]; ok {
		return fail(ErrConflict, "unit %s exists", name)
	}
	n, m := b.num*num, b.den*den
	g := gcd(n, m)
	n, m = n/g, m/g
	if n > factorMax || m > factorMax {
		return fail(ErrOverflow, "factor %d/%d is too large", n, m)
	}
	if len(c.units) >= maxUnits {
		return fail(ErrFull, "too many units")
	}
	c.units[name] = unitDef{b.dim, n, m}
	return nil
}

// @@qu_define_dimension creates a dimension with a new base unit.
func (c *Client) @@qu_define_dimension(«dimension string, unit string») error {
	c.calls++
	defer c.done()
	if err := check(dimRe, dimension, "dimension"); err != nil {
		return err
	}
	if err := check(unitRe, unit, "unit"); err != nil {
		return err
	}
	if _, ok := c.dims[dimension]; ok {
		return fail(ErrConflict, "dimension %s exists", dimension)
	}
	if _, ok := c.units[unit]; ok {
		return fail(ErrConflict, "unit %s exists", unit)
	}
	if len(c.dims) >= maxDimensions || len(c.units) >= maxUnits {
		return fail(ErrFull, "too many dimensions or units")
	}
	c.dims[dimension] = unit
	c.units[unit] = unitDef{dimension, 1, 1}
	return nil
}

// @@qu_remove_unit removes a unit that nothing uses.
func (c *Client) @@qu_remove_unit(«name string») error {
	c.calls++
	defer c.done()
	if err := check(unitRe, name, "unit"); err != nil {
		return err
	}
	d, err := c.unit(name)
	if err != nil {
		return err
	}
	if _, ok := builtinUnits[name]; ok || c.dims[d.dim] == name {
		return fail(ErrDenied, "unit %s cannot be removed", name)
	}
	for _, q := range c.regs {
		if q.Unit == name {
			return fail(ErrConflict, "unit %s is in use", name)
		}
	}
	for _, log := range c.series {
		for _, q := range log {
			if q.Unit == name {
				return fail(ErrConflict, "unit %s is in use", name)
			}
		}
	}
	delete(c.units, name)
	return nil
}

// @@qu_make returns a checked quantity.
func (c *Client) @@qu_make(«amount int64, unit string») (Quantity, error) {
	c.calls++
	defer c.done()
	q := Quantity{amount, unit}
	if err := checkQty(q); err != nil {
		return Quantity{}, err
	}
	if _, err := c.unit(unit); err != nil {
		return Quantity{}, err
	}
	return q, nil
}

// @@qu_parse reads "AMOUNT UNIT".
func (c *Client) @@qu_parse(«text string») (Quantity, error) {
	c.calls++
	defer c.done()
	m := textRe.FindStringSubmatch(text)
	if m == nil {
		return Quantity{}, fail(ErrInvalid, "bad quantity text %q", text)
	}
	v := atoi(m[2])
	if v > amountLimit {
		return Quantity{}, fail(ErrInvalid, "amount out of range in %q", text)
	}
	if _, err := c.unit(m[3]); err != nil {
		return Quantity{}, err
	}
	if m[1] == "-" {
		v = -v
	}
	return Quantity{v, m[3]}, nil
}

// @@qu_format writes "AMOUNT UNIT".
func (c *Client) @@qu_format(«q Quantity») (string, error) {
	c.calls++
	defer c.done()
	if err := checkQty(q); err != nil {
		return "", err
	}
	if _, err := c.unit(q.Unit); err != nil {
		return "", err
	}
	return fmt.Sprintf("%d %s", q.Amount, q.Unit), nil
}

// @@qu_convert returns q in another unit of its dimension, rounded by mode.
func (c *Client) @@qu_convert(«q Quantity, unit string, mode string») (Quantity, error) {
	c.calls++
	defer c.done()
	if err := checkQty(q); err != nil {
		return Quantity{}, err
	}
	if err := check(unitRe, unit, "unit"); err != nil {
		return Quantity{}, err
	}
	if err := checkMode(mode); err != nil {
		return Quantity{}, err
	}
	for _, u := range []string{q.Unit, unit} {
		if _, err := c.unit(u); err != nil {
			return Quantity{}, err
		}
	}
	v, err := c.amountIn(q, unit, mode)
	if err != nil {
		return Quantity{}, err
	}
	if v, err = bounded(v); err != nil {
		return Quantity{}, err
	}
	return Quantity{v, unit}, nil
}

// @@qu_add returns a + b in a's unit.
func (c *Client) @@qu_add(«a Quantity, b Quantity») (Quantity, error) {
	c.calls++
	defer c.done()
	return c.combine(a, b, 1)
}

// @@qu_sub returns a - b in a's unit.
func (c *Client) @@qu_sub(«a Quantity, b Quantity») (Quantity, error) {
	c.calls++
	defer c.done()
	return c.combine(a, b, -1)
}

// @@qu_scale returns q * num / den in q's unit, rounded by mode.
func (c *Client) @@qu_scale(«q Quantity, num int64, den int64, mode string») (Quantity, error) {
	c.calls++
	defer c.done()
	if err := checkQty(q); err != nil {
		return Quantity{}, err
	}
	if num < -factorMax || num > factorMax {
		return Quantity{}, fail(ErrInvalid, "bad numerator %d", num)
	}
	if den < 1 || den > factorMax {
		return Quantity{}, fail(ErrInvalid, "bad denominator %d", den)
	}
	if err := checkMode(mode); err != nil {
		return Quantity{}, err
	}
	if _, err := c.unit(q.Unit); err != nil {
		return Quantity{}, err
	}
	v, err := divRound(q.Amount*num, den, mode)
	if err != nil {
		return Quantity{}, err
	}
	if v, err = bounded(v); err != nil {
		return Quantity{}, err
	}
	return Quantity{v, q.Unit}, nil
}

// @@qu_compare returns -1, 0 or 1 as a is less than, equal to or greater than b.
func (c *Client) @@qu_compare(«a Quantity, b Quantity») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkQty(a); err != nil {
		return 0, err
	}
	if err := checkQty(b); err != nil {
		return 0, err
	}
	da, err := c.unit(a.Unit)
	if err != nil {
		return 0, err
	}
	db, err := c.unit(b.Unit)
	if err != nil {
		return 0, err
	}
	if da.dim != db.dim {
		return 0, fail(ErrMismatch, "%s is %s, %s is %s", a.Unit, da.dim, b.Unit, db.dim)
	}
	x, y := a.Amount*da.num*db.den, b.Amount*db.num*da.den
	switch {
	case x < y:
		return -1, nil
	case x > y:
		return 1, nil
	}
	return 0, nil
}

// @@qu_store sets a register, creating it if needed.
func (c *Client) @@qu_store(«name string, q Quantity») error {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return err
	}
	if err := checkQty(q); err != nil {
		return err
	}
	if _, err := c.unit(q.Unit); err != nil {
		return err
	}
	if err := c.writable(name); err != nil {
		return err
	}
	if _, ok := c.regs[name]; !ok && int64(len(c.regs)) >= c.capacity {
		return fail(ErrFull, "no free register")
	}
	c.regs[name] = q
	return nil
}

// @@qu_load returns a register's quantity.
func (c *Client) @@qu_load(«name string») (Quantity, error) {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return Quantity{}, err
	}
	return c.reg(name)
}

// @@qu_clear removes a register.
func (c *Client) @@qu_clear(«name string») error {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return err
	}
	if _, err := c.reg(name); err != nil {
		return err
	}
	if err := c.writable(name); err != nil {
		return err
	}
	delete(c.regs, name)
	return nil
}

// @@qu_exists reports whether a register exists.
func (c *Client) @@qu_exists(«name string») (bool, error) {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return false, err
	}
	_, ok := c.regs[name]
	return ok, nil
}

// @@qu_registers returns up to limit register names with the prefix that sort after after.
func (c *Client) @@qu_registers(«prefix string, after string, limit int64») ([]string, error) {
	c.calls++
	defer c.done()
	if limit < 1 || limit > 100 {
		return nil, fail(ErrInvalid, "bad limit %d", limit)
	}
	out := []string{}
	for _, r := range sortedKeys(c.regs) {
		if int64(len(out)) == limit {
			break
		}
		if strings.HasPrefix(r, prefix) && r > after {
			out = append(out, r)
		}
	}
	return out, nil
}

// @@qu_deposit adds q to a register in the register's unit.
func (c *Client) @@qu_deposit(«name string, q Quantity») (Quantity, error) {
	c.calls++
	defer c.done()
	return c.shift(name, q, 1)
}

// @@qu_withdraw subtracts q from a register in the register's unit.
func (c *Client) @@qu_withdraw(«name string, q Quantity») (Quantity, error) {
	c.calls++
	defer c.done()
	return c.shift(name, q, -1)
}

// @@qu_rebase converts a register's quantity to another unit.
func (c *Client) @@qu_rebase(«name string, unit string, mode string») (Quantity, error) {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return Quantity{}, err
	}
	if err := check(unitRe, unit, "unit"); err != nil {
		return Quantity{}, err
	}
	if err := checkMode(mode); err != nil {
		return Quantity{}, err
	}
	cur, err := c.reg(name)
	if err != nil {
		return Quantity{}, err
	}
	if _, err := c.unit(unit); err != nil {
		return Quantity{}, err
	}
	if err := c.writable(name); err != nil {
		return Quantity{}, err
	}
	v, err := c.amountIn(cur, unit, mode)
	if err != nil {
		return Quantity{}, err
	}
	if v, err = bounded(v); err != nil {
		return Quantity{}, err
	}
	c.regs[name] = Quantity{v, unit}
	return c.regs[name], nil
}

// @@qu_seal seals a register against writes.
func (c *Client) @@qu_seal(«name string») error {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return err
	}
	if _, err := c.reg(name); err != nil {
		return err
	}
	if c.sealed[name] {
		return fail(ErrConflict, "register %s is sealed", name)
	}
	c.sealed[name] = true
	return nil
}

// @@qu_unseal unseals a register.
func (c *Client) @@qu_unseal(«name string») error {
	c.calls++
	defer c.done()
	if err := check(nameRe, name, "register name"); err != nil {
		return err
	}
	if _, err := c.reg(name); err != nil {
		return err
	}
	if !c.sealed[name] {
		return fail(ErrConflict, "register %s is not sealed", name)
	}
	delete(c.sealed, name)
	return nil
}

// @@qu_record appends a reading and returns its index.
func (c *Client) @@qu_record(«series string, q Quantity») (int64, error) {
	c.calls++
	defer c.done()
	if err := check(nameRe, series, "series name"); err != nil {
		return 0, err
	}
	if err := checkQty(q); err != nil {
		return 0, err
	}
	d, err := c.unit(q.Unit)
	if err != nil {
		return 0, err
	}
	log := c.series[series]
	if len(log) > 0 && c.units[log[0].Unit].dim != d.dim {
		return 0, fail(ErrMismatch, "series %s is not %s", series, d.dim)
	}
	if len(log) >= maxReadings {
		return 0, fail(ErrFull, "series %s is full", series)
	}
	c.series[series] = append(log, q)
	return int64(len(log)), nil
}

// @@qu_readings returns up to limit readings from index start on.
func (c *Client) @@qu_readings(«series string, start int64, limit int64») ([]Quantity, error) {
	c.calls++
	defer c.done()
	if err := check(nameRe, series, "series name"); err != nil {
		return nil, err
	}
	if limit < 1 || limit > 100 {
		return nil, fail(ErrInvalid, "bad limit %d", limit)
	}
	log, err := c.seriesOf(series)
	if err != nil {
		return nil, err
	}
	if start < 0 || start > int64(len(log)) {
		return nil, fail(ErrInvalid, "bad start %d", start)
	}
	end := min(start+limit, int64(len(log)))
	return append([]Quantity{}, log[start:end]...), nil
}

// @@qu_series_length returns the number of readings in a series.
func (c *Client) @@qu_series_length(«series string») (int64, error) {
	c.calls++
	defer c.done()
	if err := check(nameRe, series, "series name"); err != nil {
		return 0, err
	}
	log, err := c.seriesOf(series)
	return int64(len(log)), err
}

// @@qu_truncate keeps a series' first length readings.
func (c *Client) @@qu_truncate(«series string, length int64») error {
	c.calls++
	defer c.done()
	if err := check(nameRe, series, "series name"); err != nil {
		return err
	}
	log, err := c.seriesOf(series)
	if err != nil {
		return err
	}
	if length < 0 || length > int64(len(log)) {
		return fail(ErrInvalid, "bad length %d", length)
	}
	c.series[series] = log[:length]
	return nil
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
