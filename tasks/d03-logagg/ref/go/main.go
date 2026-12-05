package main

import (
	"bufio"
	"fmt"
	"os"
	"sort"
	"strconv"
	"strings"
)

var levels = []string{"DEBUG", "INFO", "WARN", "ERROR"}

const topErrors = 3

func allDigits(s string, maxLen int) bool {
	if s == "" || len(s) > maxLen {
		return false
	}
	for i := 0; i < len(s); i++ {
		if s[i] < '0' || s[i] > '9' {
			return false
		}
	}
	return true
}

func isNumber(s string) bool { return allDigits(s, 9) }

func isService(s string) bool {
	if s == "" || s[0] < 'a' || s[0] > 'z' {
		return false
	}
	for i := 1; i < len(s); i++ {
		c := s[i]
		if !(c >= 'a' && c <= 'z' || c >= '0' && c <= '9' || c == '-') {
			return false
		}
	}
	return true
}

func isRequest(s string) bool {
	if s == "" {
		return false
	}
	for i := 0; i < len(s); i++ {
		c := s[i]
		if !(c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || c == '-') {
			return false
		}
	}
	return true
}

func levelIndex(s string) int {
	for i, l := range levels {
		if l == s {
			return i
		}
	}
	return -1
}

type record struct {
	ts      int64
	level   int
	service string
	latency int64
	message string
	request string
	hasReq  bool
}

// parsePairs splits a logfmt line into its key=value pairs; ok is false for a bad line.
func parsePairs(line string) (map[string]string, bool) {
	pairs := map[string]string{}
	i := 0
	for i < len(line) {
		eq := strings.IndexByte(line[i:], '=')
		if eq < 0 {
			return nil, false
		}
		key := line[i : i+eq]
		if key == "" || strings.Trim(key, "abcdefghijklmnopqrstuvwxyz") != "" {
			return nil, false
		}
		if _, dup := pairs[key]; dup {
			return nil, false
		}
		i += eq + 1
		var value strings.Builder
		if i < len(line) && line[i] == '"' {
			i++
			for {
				if i >= len(line) {
					return nil, false
				}
				c := line[i]
				if c == '"' {
					i++
					break
				}
				if c == '\\' {
					if i+1 >= len(line) || (line[i+1] != '"' && line[i+1] != '\\') {
						return nil, false
					}
					value.WriteByte(line[i+1])
					i += 2
					continue
				}
				value.WriteByte(c)
				i++
			}
		} else {
			start := i
			for i < len(line) && line[i] != ' ' && line[i] != '"' && line[i] != '=' {
				i++
			}
			if i == start {
				return nil, false
			}
			value.WriteString(line[start:i])
		}
		pairs[key] = value.String()
		if i < len(line) {
			if line[i] != ' ' {
				return nil, false
			}
			for i < len(line) && line[i] == ' ' {
				i++
			}
		}
	}
	return pairs, true
}

func parseRecord(line string) (*record, bool) {
	p, ok := parsePairs(line)
	if !ok {
		return nil, false
	}
	ts, level, svc, lat := p["ts"], levelIndex(p["level"]), p["svc"], p["lat"]
	if !allDigits(ts, 15) || level < 0 || !isService(svc) || !isNumber(lat) {
		return nil, false
	}
	req, hasReq := p["req"]
	if hasReq && !isRequest(req) {
		return nil, false
	}
	r := &record{level: level, service: svc, message: p["msg"], request: req, hasReq: hasReq}
	r.ts, _ = strconv.ParseInt(ts, 10, 64)
	r.latency, _ = strconv.ParseInt(lat, 10, 64)
	return r, true
}

func quote(s string) string {
	return strings.NewReplacer(`\`, `\\`, `"`, `\"`).Replace(s)
}

// percentile uses the nearest rank: the smallest value with at least p% of values at or below it.
func percentile(sorted []int64, p int64) int64 {
	rank := (p*int64(len(sorted)) + 99) / 100
	if rank < 1 {
		rank = 1
	}
	return sorted[rank-1]
}

// meanText is total / count rounded half up to two decimals, in exact integer arithmetic.
func meanText(total, count int64) string {
	h := (total*200 + count) / (2 * count)
	return fmt.Sprintf("%d.%02d", h/100, h%100)
}

type slo struct{ target, pct int64 }

type settings struct {
	slow, gap, quiet int64
	percentiles      []int64
	burstCount       int
	burstSpan        int64
	muted            map[string]bool
	slos             map[string]slo
	minLevel         int
	aliases          map[string]string
}

func defaultSettings() *settings {
	return &settings{
		slow: 1000, gap: 10, percentiles: []int64{50, 90, 99}, burstCount: 3, burstSpan: 60,
		muted: map[string]bool{}, slos: map[string]slo{}, aliases: map[string]string{},
	}
}

func numbers(args []string, count int) ([]int64, bool) {
	if len(args) != count {
		return nil, false
	}
	out := make([]int64, count)
	for i, a := range args {
		if !isNumber(a) {
			return nil, false
		}
		out[i], _ = strconv.ParseInt(a, 10, 64)
	}
	return out, true
}

// apply runs a directive and reports whether it was a known one with valid arguments.
func (s *settings) apply(name string, args []string) bool {
	switch name {
	case "slow", "gap", "quiet":
		v, ok := numbers(args, 1)
		if !ok {
			return false
		}
		switch name {
		case "slow":
			s.slow = v[0]
		case "gap":
			s.gap = v[0]
		default:
			s.quiet = v[0]
		}
	case "pct":
		v, ok := numbers(args, len(args))
		if !ok || len(v) < 1 || len(v) > 5 {
			return false
		}
		for i, p := range v {
			if p < 1 || p > 100 || (i > 0 && v[i-1] >= p) {
				return false
			}
		}
		s.percentiles = v
	case "burst":
		v, ok := numbers(args, 2)
		if !ok || v[0] < 1 || v[1] < 1 {
			return false
		}
		s.burstCount, s.burstSpan = int(v[0]), v[1]
	case "minlevel":
		if len(args) != 1 || levelIndex(args[0]) < 0 {
			return false
		}
		s.minLevel = levelIndex(args[0])
	case "alias":
		if len(args) != 2 || !isService(args[0]) || !isService(args[1]) {
			return false
		}
		s.aliases[args[0]] = args[1]
	case "mute", "unmute":
		if len(args) != 1 || !isService(args[0]) {
			return false
		}
		if name == "mute" {
			s.muted[args[0]] = true
		} else {
			delete(s.muted, args[0])
		}
	case "slo":
		if len(args) != 3 || !isService(args[0]) {
			return false
		}
		v, ok := numbers(args[1:], 2)
		if !ok || v[1] < 1 || v[1] > 100 {
			return false
		}
		s.slos[args[0]] = slo{v[0], v[1]}
	default:
		return false
	}
	return true
}

type serviceStats struct {
	errors, warnings, suppressed, total, first, last int64
	latencies                                        []int64
	hist                                             [4]int64
}

func (s *serviceStats) add(r *record) {
	if len(s.latencies) == 0 || r.ts < s.first {
		s.first = r.ts
	}
	if len(s.latencies) == 0 || r.ts > s.last {
		s.last = r.ts
	}
	s.total += r.latency
	s.latencies = append(s.latencies, r.latency)
	bucket := 0
	for _, b := range []int64{10, 100, 1000} {
		if r.latency >= b {
			bucket++
		}
	}
	s.hist[bucket]++
	switch levels[r.level] {
	case "ERROR":
		s.errors++
	case "WARN":
		s.warnings++
	}
}

func (s *serviceStats) sorted() []int64 {
	v := append([]int64(nil), s.latencies...)
	sort.Slice(v, func(i, j int) bool { return v[i] < v[j] })
	return v
}

func (s *serviceStats) line(name string, percentiles []int64) string {
	v := s.sorted()
	n := int64(len(v))
	var b strings.Builder
	fmt.Fprintf(&b, "%s n=%d err=%d warn=%d", name, n, s.errors, s.warnings)
	for _, p := range percentiles {
		fmt.Fprintf(&b, " p%d=%d", p, percentile(v, p))
	}
	fmt.Fprintf(&b, " max=%d mean=%s supp=%d hist=%d/%d/%d/%d span=%d-%d", v[n-1], meanText(s.total, n),
		s.suppressed, s.hist[0], s.hist[1], s.hist[2], s.hist[3], s.first, s.last)
	return b.String()
}

type trace struct {
	count, first, last int64
	services           map[string]bool
	failed             bool
}

func (t *trace) add(r *record) {
	if t.count == 0 || r.ts < t.first {
		t.first = r.ts
	}
	if t.count == 0 || r.ts > t.last {
		t.last = r.ts
	}
	t.count++
	t.services[r.service] = true
	t.failed = t.failed || levels[r.level] == "ERROR"
}

func sortedKeys[V any](m map[string]V) []string {
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	return keys
}

type aggregator struct {
	out           []string
	cfg           *settings
	stats         map[string]*serviceStats
	levelCounts   [4]int64
	errorMessages map[string]int64
	traces        map[string]*trace
	recentErrors  map[string][]int64
	lastAlert     map[string]int64
	records       int64
	bad           int64
	skipped       int64
	duplicates    int64
	previous      string
	hasPrevious   bool
	lastTS        int64
	hasLastTS     bool
	pending       *record
	seenRecord    bool
	window        int64
	current       int64
	hasCurrent    bool
	late          int64
}

func newAggregator() *aggregator {
	return &aggregator{
		cfg: defaultSettings(), stats: map[string]*serviceStats{}, errorMessages: map[string]int64{},
		traces: map[string]*trace{}, recentErrors: map[string][]int64{}, lastAlert: map[string]int64{},
	}
}

func (a *aggregator) emit(format string, args ...any) {
	a.out = append(a.out, fmt.Sprintf(format, args...))
}

func (a *aggregator) badLine(number int) {
	a.bad++
	a.emit("bad %d", number)
}

func (a *aggregator) directive(line string, number int) {
	words := strings.Split(line[1:], " ")
	if len(words) == 1 && words[0] == "checkpoint" {
		a.emit("checkpoint %d n=%d bad=%d", number, a.records, a.bad)
	} else if words[0] == "window" {
		v, ok := numbers(words[1:], 1)
		if !ok || v[0] < 1 || a.window > 0 || a.seenRecord {
			a.badLine(number)
			return
		}
		a.window = v[0]
	} else if !a.cfg.apply(words[0], words[1:]) {
		a.badLine(number)
	}
}

// burst reports whether this error completes a burst.
func (a *aggregator) burst(r *record) bool {
	times := a.recentErrors[r.service]
	for len(times) > 0 && times[0] <= r.ts-a.cfg.burstSpan {
		times = times[1:]
	}
	times = append(times, r.ts)
	a.recentErrors[r.service] = times
	return len(times) == a.cfg.burstCount
}

func (a *aggregator) alert(r *record, stats *serviceStats) {
	if a.cfg.muted[r.service] {
		return
	}
	if last, ok := a.lastAlert[r.service]; ok && r.ts < last+a.cfg.gap {
		stats.suppressed++
		return
	}
	a.lastAlert[r.service] = r.ts
	if r.message == "" {
		a.emit("alert %d %s", r.ts, r.service)
	} else {
		a.emit("alert %d %s: %s", r.ts, r.service, r.message)
	}
}

func (a *aggregator) record(r *record) {
	if target, ok := a.cfg.aliases[r.service]; ok {
		r.service = target
	}
	if r.level < a.cfg.minLevel {
		a.skipped++
		return
	}
	if a.window > 0 {
		index := r.ts / a.window
		if a.hasCurrent && index < a.current {
			a.late++
			a.emit("late %d %s", r.ts, r.service)
			return
		}
		if a.hasCurrent && index > a.current {
			a.closeWindow()
		}
		a.current, a.hasCurrent = index, true
	}
	if a.cfg.quiet > 0 && a.hasLastTS && r.ts-a.lastTS >= a.cfg.quiet {
		a.emit("quiet %d %d", a.lastTS, r.ts)
	}
	a.lastTS, a.hasLastTS = r.ts, true
	a.records++
	stats := a.stats[r.service]
	if stats == nil {
		stats = &serviceStats{}
		a.stats[r.service] = stats
	}
	stats.add(r)
	a.levelCounts[r.level]++
	if r.hasReq {
		t := a.traces[r.request]
		if t == nil {
			t = &trace{services: map[string]bool{}}
			a.traces[r.request] = t
		}
		t.add(r)
	}
	if r.latency >= a.cfg.slow {
		a.emit("slow %d %s %d", r.ts, r.service, r.latency)
	}
	if levels[r.level] != "ERROR" {
		return
	}
	a.errorMessages[r.message]++
	if a.burst(r) {
		a.emit("burst %d %s", r.ts, r.service)
	}
	a.alert(r, stats)
}

func (a *aggregator) feed(line string, number int) {
	if strings.Trim(line, " \t") == "" {
		return
	}
	if a.hasPrevious && line == a.previous {
		a.duplicates++
		return
	}
	a.previous, a.hasPrevious = line, true
	if (line[0] == ' ' || line[0] == '\t') && a.pending != nil {
		text := strings.Trim(line, " \t")
		if a.pending.message == "" {
			a.pending.message = text
		} else {
			a.pending.message += " | " + text
		}
		return
	}
	a.completePending()
	if strings.HasPrefix(line, "#") {
		a.directive(line, number)
		return
	}
	r, ok := parseRecord(line)
	if !ok {
		a.badLine(number)
		return
	}
	a.seenRecord = true
	a.pending = r
}

// completePending processes the pending record once no continuation line can follow it.
func (a *aggregator) completePending() {
	if a.pending != nil {
		r := a.pending
		a.pending = nil
		a.record(r)
	}
}

func (a *aggregator) closeWindow() {
	start := a.current * a.window
	a.emit("window %d %d", start, start+a.window)
	a.reportServices()
	a.stats = map[string]*serviceStats{}
}

func (a *aggregator) reportServices() {
	for _, name := range sortedKeys(a.stats) {
		a.out = append(a.out, a.stats[name].line(name, a.cfg.percentiles))
	}
	for _, name := range sortedKeys(a.cfg.slos) {
		stats, ok := a.stats[name]
		if !ok {
			continue
		}
		s := a.cfg.slos[name]
		actual := percentile(stats.sorted(), s.pct)
		verdict := "ok"
		if actual > s.target {
			verdict = "breach"
		}
		a.emit("slo %s p%d=%d target=%d %s", name, s.pct, actual, s.target, verdict)
	}
}

func (a *aggregator) reportTail() {
	parts := make([]string, len(levels))
	for i, l := range levels {
		parts[i] = fmt.Sprintf("%s=%d", l, a.levelCounts[i])
	}
	a.emit("levels %s", strings.Join(parts, " "))
	messages := sortedKeys(a.errorMessages)
	sort.SliceStable(messages, func(i, j int) bool {
		return a.errorMessages[messages[i]] > a.errorMessages[messages[j]]
	})
	for i := 0; i < len(messages) && i < topErrors; i++ {
		a.emit("top %d \"%s\"", a.errorMessages[messages[i]], quote(messages[i]))
	}
	for _, req := range sortedKeys(a.traces) {
		t := a.traces[req]
		if t.count < 2 {
			continue
		}
		status := "ok"
		if t.failed {
			status = "failed"
		}
		a.emit("trace %s n=%d span=%d svc=%s status=%s", req, t.count, t.last-t.first,
			strings.Join(sortedKeys(t.services), ","), status)
	}
}

func (a *aggregator) finish() {
	a.completePending()
	if a.window == 0 {
		a.reportServices()
	} else if a.hasCurrent {
		a.closeWindow()
	}
	a.reportTail()
	total := fmt.Sprintf("total n=%d bad=%d skipped=%d dup=%d", a.records, a.bad, a.skipped, a.duplicates)
	if a.window > 0 {
		total += fmt.Sprintf(" late=%d", a.late)
	}
	a.out = append(a.out, total)
}

func main() {
	agg := newAggregator()
	reader := bufio.NewReaderSize(os.Stdin, 1<<16)
	for number := 1; ; number++ {
		line, err := reader.ReadString('\n')
		if line == "" && err != nil {
			break
		}
		agg.feed(strings.TrimSuffix(line, "\n"), number)
	}
	agg.finish()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, l := range agg.out {
		fmt.Fprintln(w, l)
	}
}
