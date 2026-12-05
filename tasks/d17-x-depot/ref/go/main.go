package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/gridline"
	"lr/ledger"
	"lr/parcelpost"
	"lr/quant"
)

const tries = 3

// sentinels lists every library's error values; each one's text is its kind.
var sentinels = []error{
	gridline.ErrInvalid, gridline.ErrNotFound, gridline.ErrConflict, gridline.ErrOutOfBounds, gridline.ErrBusy,
	gridline.ErrLocked, gridline.ErrUnreachable, gridline.ErrFull,
	quant.ErrInvalid, quant.ErrNotFound, quant.ErrConflict, quant.ErrDenied, quant.ErrBusy, quant.ErrMismatch,
	quant.ErrInexact, quant.ErrInsufficient, quant.ErrOverflow, quant.ErrFull,
	parcelpost.ErrInvalid, parcelpost.ErrNotFound, parcelpost.ErrConflict, parcelpost.ErrDenied,
	parcelpost.ErrBadAddress, parcelpost.ErrUnavailable, parcelpost.ErrExpired, parcelpost.ErrInsufficient,
	parcelpost.ErrRetryable, parcelpost.ErrIllegal,
	ledger.ErrInvalid, ledger.ErrNotFound, ledger.ErrConflict, ledger.ErrUnbalanced, ledger.ErrClosed,
	ledger.ErrRetryable,
}

func kind(err error) string {
	for _, s := range sentinels {
		if errors.Is(err, s) {
			return s.Error()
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

type bin struct{ x, y, stock int64 }

type take struct {
	bin *bin
	n   int64
}

type item struct {
	mass, cost quant.Quantity
	failure    error
}

type depot struct {
	grid                  *gridline.Client
	units                 *quant.Client
	post                  *parcelpost.Client
	books                 *ledger.Client
	account, dock         string
	mapName, value        string
	date                  int64
	bins                  map[int64][]*bin
	items                 map[int64]*item
	shipped, cost, postal int64
}

// setup reads the map once: the bins of every SKU, in row-major order,
// leaving out locked cells.
func (d *depot) setup() error {
	area, err := d.grid.@@gl_extent(«d.mapName»)
	if err != nil {
		return err
	}
	skus, err := d.grid.@@gl_read_rect(«d.mapName, "sku", area»)
	if err != nil {
		return err
	}
	stock, err := d.grid.@@gl_read_rect(«d.mapName, "stock", area»)
	if err != nil {
		return err
	}
	locks, err := d.grid.@@gl_locks(«d.mapName»)
	if err != nil {
		return err
	}
	d.bins = map[int64][]*bin{}
	for y := int64(0); y < area.H; y++ {
		for x := int64(0); x < area.W; x++ {
			i := y*area.W + x
			locked := false
			for _, l := range locks {
				r := l.Area
				locked = locked || (r.X <= x && x < r.X+r.W && r.Y <= y && y < r.Y+r.H)
			}
			if skus[i] != 0 && !locked {
				d.bins[skus[i]] = append(d.bins[skus[i]], &bin{x, y, stock[i]})
			}
		}
	}
	return nil
}

// item loads the SKU's unit mass and unit cost, once per run.
func (d *depot) item(sku int64) *item {
	if it, ok := d.items[sku]; ok {
		return it
	}
	it := &item{}
	it.mass, it.failure = d.units.@@qu_load(«"mass_" + strconv.FormatInt(sku, 10)»)
	if it.failure == nil {
		it.cost, it.failure = d.units.@@qu_load(«"cost_" + strconv.FormatInt(sku, 10)»)
	}
	d.items[sku] = it
	return it
}

// shift shifts a bin's stock, trying again while busy, up to limit attempts
// (0 for no limit).
func (d *depot) shift(b *bin, delta int64, limit int) error {
	for n := 1; ; n++ {
		_, err := d.grid.@@gl_shift(«d.mapName, "stock", gridline.Rect{X: b.x, Y: b.y, W: 1, H: 1}, delta»)
		if err == nil {
			b.stock += delta
			return nil
		}
		if !errors.Is(err, gridline.ErrBusy) || n == limit {
			return err
		}
	}
}

func (d *depot) putBack(taken []take) {
	for _, t := range taken {
		must(0, d.shift(t.bin, t.n, 0))
	}
}

// take takes qty units from the SKU's bins; it returns the bins and amounts
// taken, or what to print.
func (d *depot) take(sku, qty int64) ([]take, string) {
	var plan []take
	left := qty
	for _, b := range d.bins[sku] {
		if left == 0 {
			break
		}
		if b.stock > 0 {
			n := min(b.stock, left)
			plan = append(plan, take{b, n})
			left -= n
		}
	}
	if left > 0 {
		return nil, "short"
	}
	var taken []take
	for _, t := range plan {
		if err := d.shift(t.bin, -t.n, tries); err != nil {
			d.putBack(taken)
			return nil, kind(err)
		}
		taken = append(taken, t)
	}
	return taken, ""
}

// buy buys a label for the parcel, or returns the failure that ends trying.
func (d *depot) buy(parcel, carrier, service string) (string, error) {
	quote, err := d.post.@@pp_get_quote(«parcel, carrier, service»)
	if err != nil {
		return "", err
	}
	failed := 0
	for {
		label, err := d.post.@@pp_buy_label(«quote»)
		switch {
		case err == nil:
			return label, nil
		case errors.Is(err, parcelpost.ErrRetryable):
			failed++
			if failed == tries {
				return "", err
			}
		case errors.Is(err, parcelpost.ErrExpired):
			if quote, err = d.post.@@pp_get_quote(«parcel, carrier, service»); err != nil {
				return "", err
			}
		default:
			return "", err
		}
	}
}

func (d *depot) void(label string) {
	for {
		_, err := d.post.@@pp_void_label(«label»)
		if !errors.Is(err, parcelpost.ErrRetryable) {
			must(0, err)
			return
		}
	}
}

func (d *depot) withdraw(amount int64) error {
	q := quant.Quantity{Amount: amount, Unit: "ct"}
	for n := 1; ; n++ {
		_, err := d.units.@@qu_withdraw(«d.value, q»)
		if err == nil || !errors.Is(err, quant.ErrBusy) || n == tries {
			return err
		}
	}
}

func (d *depot) refund(amount int64) {
	q := quant.Quantity{Amount: amount, Unit: "ct"}
	for {
		_, err := d.units.@@qu_deposit(«d.value, q»)
		if !errors.Is(err, quant.ErrBusy) {
			must(0, err)
			return
		}
	}
}

// book returns the entry's sequence number, or the kind of the failure.
func (d *depot) book(key, carrier string, cost, price int64) (int64, string) {
	books := d.books
	draft := must(books.@@lg_new_draft(«"ord"»))
	lines := []struct {
		account string
		amount  int64
	}{{"cogs", cost}, {"inventory", -cost}, {"shipping:" + carrier, price}, {"postage", -price}}
	var err error
	for _, l := range lines {
		if err = books.@@lg_draft_add(«draft, l.account, l.amount»); err != nil {
			break
		}
	}
	if err == nil {
		for n := 0; n < tries; n++ {
			seq, e := books.@@lg_post(«draft, key, d.date»)
			if e == nil {
				return seq, ""
			}
			if err = e; !errors.Is(e, ledger.ErrRetryable) {
				break
			}
		}
	}
	if errors.Is(err, ledger.ErrRetryable) {
		// A retryable failure may hide a commit, and only the key can tell.
		seq, e := books.@@lg_entry_by_key(«key»)
		if e == nil {
			return seq, ""
		}
		if !errors.Is(e, ledger.ErrNotFound) {
			panic(e)
		}
	}
	must(0, books.@@lg_draft_discard(«draft»))
	return 0, kind(err)
}

func (d *depot) order(f []string) string {
	oid, dst, carrier, service := f[0], f[3], f[7], f[8]
	var n [6]int64
	for i, k := range []int{1, 2, 4, 5, 6} {
		n[i], _ = strconv.ParseInt(f[k], 10, 64)
	}
	sku, qty, length, width, height := n[0], n[1], n[2], n[3], n[4]
	key := "ord:" + oid
	seq, err := d.books.@@lg_entry_by_key(«key»)
	if err == nil {
		return fmt.Sprintf("booked %d", seq)
	}
	if !errors.Is(err, ledger.ErrNotFound) {
		return kind(err)
	}
	it := d.item(sku)
	if it.failure != nil {
		return kind(it.failure)
	}
	var weight, cost quant.Quantity
	totalMass, err := d.units.@@qu_scale(«it.mass, qty, 1, "exact"»)
	if err == nil {
		weight, err = d.units.@@qu_convert(«totalMass, "g", "ceil"»)
	}
	if err == nil {
		var totalCost quant.Quantity
		if totalCost, err = d.units.@@qu_scale(«it.cost, qty, 1, "exact"»); err == nil {
			cost, err = d.units.@@qu_convert(«totalCost, "ct", "exact"»)
		}
	}
	if err != nil {
		return kind(err)
	}
	taken, why := d.take(sku, qty)
	if why != "" {
		return why
	}
	parcel, err := d.post.@@pp_create_parcel(«d.account, weight.Amount, length, width, height»)
	if err != nil {
		d.putBack(taken)
		return kind(err)
	}
	var label string
	err = d.post.@@pp_set_route(«parcel, d.dock, dst»)
	if err == nil {
		label, err = d.buy(parcel, carrier, service)
	}
	if err != nil {
		must(0, d.post.@@pp_cancel_parcel(«parcel»))
		d.putBack(taken)
		return kind(err)
	}
	price := must(d.post.@@pp_label_price(«label»))
	if err := d.withdraw(cost.Amount); err != nil {
		why = "unvalued " + kind(err)
	} else {
		seq, failed := d.book(key, carrier, cost.Amount, price)
		if failed == "" {
			d.shipped++
			d.cost += cost.Amount
			d.postal += price
			return fmt.Sprintf("shipped %s %s weight %d cost %d price %d as %d", parcel, label, weight.Amount,
				cost.Amount, price, seq)
		}
		d.refund(cost.Amount)
		why = "voided " + failed
	}
	d.void(label)
	must(0, d.post.@@pp_cancel_parcel(«parcel»))
	d.putBack(taken)
	return why
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	cfg := map[string][]string{}
	var orders [][]string
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 0:
		case f[0] == "order":
			orders = append(orders, f[1:])
		default:
			cfg[f[0]] = f[1:]
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	date, _ := strconv.ParseInt(cfg["date"][0], 10, 64)
	d := &depot{grid: gridline.Connect(), units: quant.Connect(), post: parcelpost.Connect(), books: ledger.Connect(),
		account: cfg["account"][0], dock: cfg["dock"][0], mapName: cfg["map"][0], value: cfg["value"][0], date: date,
		items: map[int64]*item{}}
	if err := d.setup(); err != nil {
		fmt.Fprintf(out, "map: %s\n", kind(err))
		return
	}
	for _, f := range orders {
		fmt.Fprintf(out, "%s: %s\n", f[0], d.order(f))
	}
	value := ""
	held, err := d.units.@@qu_load(«d.value»)
	if err == nil {
		value, err = d.units.@@qu_format(«held»)
	}
	if err != nil {
		value = kind(err)
	}
	fmt.Fprintf(out, "shipped %d cost %d postage %d value %s\n", d.shipped, d.cost, d.postal, value)
}
