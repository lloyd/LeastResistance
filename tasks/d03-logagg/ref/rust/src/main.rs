use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet, VecDeque};
use std::io::{self, BufRead, BufWriter, Write};

const LEVELS: [&str; 4] = ["DEBUG", "INFO", "WARN", "ERROR"];
const HIST_BOUNDS: [u64; 3] = [10, 100, 1000];
const TOP_ERRORS: usize = 3;

fn all_digits(s: &str, max_len: usize) -> bool {
    !s.is_empty() && s.len() <= max_len && s.bytes().all(|b| b.is_ascii_digit())
}

fn is_number(s: &str) -> bool {
    all_digits(s, 9)
}

fn is_service(s: &str) -> bool {
    let mut bytes = s.bytes();
    matches!(bytes.next(), Some(b'a'..=b'z'))
        && bytes.all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-')
}

fn is_request(s: &str) -> bool {
    !s.is_empty() && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-')
}

fn level_index(s: &str) -> Option<usize> {
    LEVELS.iter().position(|l| *l == s)
}

#[derive(Clone, Debug)]
struct Record {
    ts: u64,
    level: usize,
    service: String,
    latency: u64,
    message: String,
    request: Option<String>,
}

/// Splits a logfmt line into its key=value pairs; None if the line is bad.
fn parse_pairs(line: &str) -> Option<HashMap<String, String>> {
    let b = line.as_bytes();
    let mut pairs = HashMap::new();
    let mut i = 0;
    while i < b.len() {
        let eq = i + line[i..].find('=')?;
        let key = &line[i..eq];
        if key.is_empty() || !key.bytes().all(|c| c.is_ascii_lowercase()) || pairs.contains_key(key) {
            return None;
        }
        i = eq + 1;
        let mut value = Vec::new();
        if b.get(i) == Some(&b'"') {
            i += 1;
            loop {
                match b.get(i)? {
                    b'"' => {
                        i += 1;
                        break;
                    }
                    b'\\' => {
                        let next = *b.get(i + 1)?;
                        if next != b'"' && next != b'\\' {
                            return None;
                        }
                        value.push(next);
                        i += 2;
                    }
                    &c => {
                        value.push(c);
                        i += 1;
                    }
                }
            }
        } else {
            let start = i;
            while i < b.len() && !matches!(b[i], b' ' | b'"' | b'=') {
                i += 1;
            }
            if i == start {
                return None;
            }
            value.extend_from_slice(&b[start..i]);
        }
        pairs.insert(key.to_string(), String::from_utf8(value).ok()?);
        if i < b.len() {
            if b[i] != b' ' {
                return None;
            }
            while i < b.len() && b[i] == b' ' {
                i += 1;
            }
        }
    }
    Some(pairs)
}

fn parse_record(line: &str) -> Option<Record> {
    let mut pairs = parse_pairs(line)?;
    let ts = pairs.get("ts").filter(|v| all_digits(v, 15))?.parse().ok()?;
    let level = level_index(pairs.get("level")?)?;
    let service = pairs.remove("svc").filter(|v| is_service(v))?;
    let latency = pairs.get("lat").filter(|v| is_number(v))?.parse().ok()?;
    let request = pairs.remove("req");
    if request.as_deref().is_some_and(|r| !is_request(r)) {
        return None;
    }
    let message = pairs.remove("msg").unwrap_or_default();
    Some(Record { ts, level, service, latency, message, request })
}

fn quote(text: &str) -> String {
    text.replace('\\', "\\\\").replace('"', "\\\"")
}

/// Nearest rank: the smallest value with at least p% of values at or below it.
fn percentile(sorted: &[u64], p: u64) -> u64 {
    let rank = (p * sorted.len() as u64).div_ceil(100).max(1);
    sorted[rank as usize - 1]
}

/// total / count rounded half up to two decimals, in exact integer arithmetic.
fn mean_text(total: u64, count: u64) -> String {
    let hundredths = (total * 200 + count) / (2 * count);
    format!("{}.{:02}", hundredths / 100, hundredths % 100)
}

struct Settings {
    slow: u64,
    gap: u64,
    quiet: u64,
    percentiles: Vec<u64>,
    burst_count: usize,
    burst_span: u64,
    muted: HashSet<String>,
    slos: BTreeMap<String, (u64, u64)>,
    min_level: usize,
    aliases: HashMap<String, String>,
}

impl Default for Settings {
    fn default() -> Self {
        Settings {
            slow: 1000,
            gap: 10,
            quiet: 0,
            percentiles: vec![50, 90, 99],
            burst_count: 3,
            burst_span: 60,
            muted: HashSet::new(),
            slos: BTreeMap::new(),
            min_level: 0,
            aliases: HashMap::new(),
        }
    }
}

fn numbers(args: &[&str], count: usize) -> Option<Vec<u64>> {
    if args.len() != count || !args.iter().all(|a| is_number(a)) {
        return None;
    }
    args.iter().map(|a| a.parse().ok()).collect()
}

impl Settings {
    /// Applies a directive; None unless it is a known one with valid arguments.
    fn apply(&mut self, name: &str, args: &[&str]) -> Option<()> {
        match name {
            "slow" => self.slow = numbers(args, 1)?[0],
            "gap" => self.gap = numbers(args, 1)?[0],
            "quiet" => self.quiet = numbers(args, 1)?[0],
            "pct" => {
                let values = numbers(args, args.len())?;
                let valid = (1..=5).contains(&values.len())
                    && values.iter().all(|v| (1..=100).contains(v))
                    && values.windows(2).all(|w| w[0] < w[1]);
                if !valid {
                    return None;
                }
                self.percentiles = values;
            }
            "burst" => {
                let v = numbers(args, 2)?;
                if v[0] < 1 || v[1] < 1 {
                    return None;
                }
                self.burst_count = v[0] as usize;
                self.burst_span = v[1];
            }
            "minlevel" if args.len() == 1 => self.min_level = level_index(args[0])?,
            "alias" if args.len() == 2 && args.iter().all(|a| is_service(a)) => {
                self.aliases.insert(args[0].to_string(), args[1].to_string());
            }
            "mute" if args.len() == 1 && is_service(args[0]) => {
                self.muted.insert(args[0].to_string());
            }
            "unmute" if args.len() == 1 && is_service(args[0]) => {
                self.muted.remove(args[0]);
            }
            "slo" if args.len() == 3 && is_service(args[0]) => {
                let v = numbers(&args[1..], 2)?;
                if !(1..=100).contains(&v[1]) {
                    return None;
                }
                self.slos.insert(args[0].to_string(), (v[0], v[1]));
            }
            _ => return None,
        }
        Some(())
    }
}

#[derive(Default)]
struct ServiceStats {
    errors: u64,
    warnings: u64,
    suppressed: u64,
    total: u64,
    first: u64,
    last: u64,
    latencies: Vec<u64>,
    hist: [u64; 4],
}

impl ServiceStats {
    fn add(&mut self, rec: &Record) {
        if self.latencies.is_empty() {
            self.first = rec.ts;
            self.last = rec.ts;
        }
        self.first = self.first.min(rec.ts);
        self.last = self.last.max(rec.ts);
        self.total += rec.latency;
        self.latencies.push(rec.latency);
        self.hist[HIST_BOUNDS.iter().filter(|&&b| rec.latency >= b).count()] += 1;
        match LEVELS[rec.level] {
            "ERROR" => self.errors += 1,
            "WARN" => self.warnings += 1,
            _ => {}
        }
    }

    fn sorted(&self) -> Vec<u64> {
        let mut v = self.latencies.clone();
        v.sort_unstable();
        v
    }

    fn line(&self, name: &str, percentiles: &[u64]) -> String {
        let values = self.sorted();
        let n = values.len() as u64;
        let pcts: Vec<String> = percentiles.iter().map(|&p| format!("p{}={}", p, percentile(&values, p))).collect();
        let hist: Vec<String> = self.hist.iter().map(|h| h.to_string()).collect();
        format!(
            "{} n={} err={} warn={} {} max={} mean={} supp={} hist={} span={}-{}",
            name,
            n,
            self.errors,
            self.warnings,
            pcts.join(" "),
            values[values.len() - 1],
            mean_text(self.total, n),
            self.suppressed,
            hist.join("/"),
            self.first,
            self.last
        )
    }
}

#[derive(Default)]
struct Trace {
    count: u64,
    first: u64,
    last: u64,
    services: BTreeSet<String>,
    failed: bool,
}

impl Trace {
    fn add(&mut self, rec: &Record) {
        if self.count == 0 {
            self.first = rec.ts;
            self.last = rec.ts;
        }
        self.first = self.first.min(rec.ts);
        self.last = self.last.max(rec.ts);
        self.count += 1;
        self.services.insert(rec.service.clone());
        self.failed |= LEVELS[rec.level] == "ERROR";
    }
}

#[derive(Default)]
struct Aggregator {
    out: Vec<String>,
    settings: Settings,
    stats: BTreeMap<String, ServiceStats>,
    levels: [u64; 4],
    error_messages: HashMap<String, u64>,
    traces: BTreeMap<String, Trace>,
    recent_errors: HashMap<String, VecDeque<u64>>,
    last_alert: HashMap<String, u64>,
    records: u64,
    bad: u64,
    skipped: u64,
    duplicates: u64,
    previous: Option<String>,
    last_ts: Option<u64>,
    pending: Option<Record>,
    seen_record: bool,
    window: Option<u64>,
    current: Option<u64>,
    late: u64,
}

impl Aggregator {
    fn emit(&mut self, line: String) {
        self.out.push(line);
    }

    fn bad_line(&mut self, number: usize) {
        self.bad += 1;
        self.emit(format!("bad {}", number));
    }

    fn directive(&mut self, line: &str, number: usize) {
        let words: Vec<&str> = line[1..].split(' ').collect();
        if words == ["checkpoint"] {
            let text = format!("checkpoint {} n={} bad={}", number, self.records, self.bad);
            self.emit(text);
        } else if words[0] == "window" {
            match numbers(&words[1..], 1) {
                Some(v) if v[0] >= 1 && self.window.is_none() && !self.seen_record => self.window = Some(v[0]),
                _ => self.bad_line(number),
            }
        } else if self.settings.apply(words[0], &words[1..]).is_none() {
            self.bad_line(number);
        }
    }

    /// True when this error completes a burst.
    fn burst(&mut self, rec: &Record) -> bool {
        let span = self.settings.burst_span;
        let times = self.recent_errors.entry(rec.service.clone()).or_default();
        while times.front().is_some_and(|&t| t + span <= rec.ts) {
            times.pop_front();
        }
        times.push_back(rec.ts);
        times.len() == self.settings.burst_count
    }

    fn alert(&mut self, rec: &Record) {
        if self.settings.muted.contains(&rec.service) {
            return;
        }
        if let Some(&last) = self.last_alert.get(&rec.service) {
            if rec.ts < last + self.settings.gap {
                if let Some(stats) = self.stats.get_mut(&rec.service) {
                    stats.suppressed += 1;
                }
                return;
            }
        }
        self.last_alert.insert(rec.service.clone(), rec.ts);
        if rec.message.is_empty() {
            self.emit(format!("alert {} {}", rec.ts, rec.service));
        } else {
            self.emit(format!("alert {} {}: {}", rec.ts, rec.service, rec.message));
        }
    }

    fn record(&mut self, mut rec: Record) {
        if let Some(target) = self.settings.aliases.get(&rec.service) {
            rec.service = target.clone();
        }
        if rec.level < self.settings.min_level {
            self.skipped += 1;
            return;
        }
        if let Some(width) = self.window {
            let index = rec.ts / width;
            match self.current {
                Some(current) if index < current => {
                    self.late += 1;
                    self.emit(format!("late {} {}", rec.ts, rec.service));
                    return;
                }
                Some(current) if index > current => self.close_window(current, width),
                _ => {}
            }
            self.current = Some(index);
        }
        if let Some(prev) = self.last_ts {
            if self.settings.quiet > 0 && rec.ts >= prev + self.settings.quiet {
                self.emit(format!("quiet {} {}", prev, rec.ts));
            }
        }
        self.last_ts = Some(rec.ts);
        self.records += 1;
        self.stats.entry(rec.service.clone()).or_default().add(&rec);
        self.levels[rec.level] += 1;
        if let Some(req) = &rec.request {
            self.traces.entry(req.clone()).or_default().add(&rec);
        }
        if rec.latency >= self.settings.slow {
            self.emit(format!("slow {} {} {}", rec.ts, rec.service, rec.latency));
        }
        if LEVELS[rec.level] != "ERROR" {
            return;
        }
        *self.error_messages.entry(rec.message.clone()).or_default() += 1;
        if self.burst(&rec) {
            self.emit(format!("burst {} {}", rec.ts, rec.service));
        }
        self.alert(&rec);
    }

    /// A record is processed once no continuation line can follow it.
    fn complete_pending(&mut self) {
        if let Some(rec) = self.pending.take() {
            self.record(rec);
        }
    }

    fn feed(&mut self, line: &str, number: usize) {
        let trimmed = line.trim_matches(|c| c == ' ' || c == '\t');
        if trimmed.is_empty() {
            return;
        }
        if self.previous.as_deref() == Some(line) {
            self.duplicates += 1;
            return;
        }
        self.previous = Some(line.to_string());
        if line.starts_with([' ', '\t']) {
            if let Some(rec) = self.pending.as_mut() {
                if !rec.message.is_empty() {
                    rec.message.push_str(" | ");
                }
                rec.message.push_str(trimmed);
                return;
            }
        }
        self.complete_pending();
        if line.starts_with('#') {
            self.directive(line, number);
        } else {
            match parse_record(line) {
                Some(rec) => {
                    self.seen_record = true;
                    self.pending = Some(rec);
                }
                None => self.bad_line(number),
            }
        }
    }

    fn report_services(&mut self) {
        let lines: Vec<String> =
            self.stats.iter().map(|(name, s)| s.line(name, &self.settings.percentiles)).collect();
        self.out.extend(lines);
    }

    fn report_slos(&mut self) {
        let mut lines = Vec::new();
        for (name, &(target, p)) in &self.settings.slos {
            if let Some(stats) = self.stats.get(name) {
                let actual = percentile(&stats.sorted(), p);
                let verdict = if actual <= target { "ok" } else { "breach" };
                lines.push(format!("slo {} p{}={} target={} {}", name, p, actual, target, verdict));
            }
        }
        self.out.extend(lines);
    }

    fn report_tail(&mut self) {
        let levels: Vec<String> = LEVELS.iter().zip(self.levels).map(|(l, n)| format!("{}={}", l, n)).collect();
        self.emit(format!("levels {}", levels.join(" ")));
        let mut top: Vec<(&String, &u64)> = self.error_messages.iter().collect();
        top.sort_by(|a, b| b.1.cmp(a.1).then_with(|| a.0.cmp(b.0)));
        let lines: Vec<String> =
            top.iter().take(TOP_ERRORS).map(|(m, c)| format!("top {} \"{}\"", c, quote(m))).collect();
        self.out.extend(lines);
    }

    fn report_traces(&mut self) {
        let mut lines = Vec::new();
        for (req, t) in self.traces.iter().filter(|(_, t)| t.count >= 2) {
            let services: Vec<&str> = t.services.iter().map(String::as_str).collect();
            let status = if t.failed { "failed" } else { "ok" };
            lines.push(format!(
                "trace {} n={} span={} svc={} status={}",
                req,
                t.count,
                t.last - t.first,
                services.join(","),
                status
            ));
        }
        self.out.extend(lines);
    }

    fn close_window(&mut self, index: u64, width: u64) {
        self.emit(format!("window {} {}", index * width, (index + 1) * width));
        self.report_services();
        self.report_slos();
        self.stats.clear();
    }

    fn finish(&mut self) {
        self.complete_pending();
        match (self.window, self.current) {
            (None, _) => {
                self.report_services();
                self.report_slos();
            }
            (Some(width), Some(index)) => self.close_window(index, width),
            (Some(_), None) => {}
        }
        self.report_tail();
        self.report_traces();
        let mut total = format!(
            "total n={} bad={} skipped={} dup={}",
            self.records, self.bad, self.skipped, self.duplicates
        );
        if self.window.is_some() {
            total.push_str(&format!(" late={}", self.late));
        }
        self.emit(total);
    }
}

fn main() -> io::Result<()> {
    let stdin = io::stdin();
    let mut agg = Aggregator::default();
    for (i, line) in stdin.lock().split(b'\n').enumerate() {
        let line = String::from_utf8_lossy(&line?).into_owned();
        agg.feed(&line, i + 1);
    }
    agg.finish();
    let stdout = io::stdout();
    let mut out = BufWriter::new(stdout.lock());
    for line in &agg.out {
        writeln!(out, "{}", line)?;
    }
    out.flush()
}
