"use strict";

const fs = require("fs");

const LEVELS = ["DEBUG", "INFO", "WARN", "ERROR"];
const ERROR = 3;
const WARN = 2;
const TOP_ERRORS = 3;
const MAX_PERCENTILES = 5;

const KEY_RE = /^[a-z]+$/;
const TS_RE = /^[0-9]{1,15}$/;
const NUMBER_RE = /^[0-9]{1,9}$/;
const SERVICE_RE = /^[a-z][a-z0-9-]*$/;
const REQUEST_RE = /^[A-Za-z0-9-]+$/;
const BLANK_RE = /^[ \t]*$/;

class Record {
  constructor(ts, level, service, latency, message, request) {
    this.ts = ts;
    this.level = level;
    this.service = service;
    this.latency = latency;
    this.message = message;
    this.request = request;
  }
}

/**
 * Splits a logfmt line into a Map of its pairs, or returns null for a
 * malformed line.
 */
function parsePairs(line) {
  const pairs = new Map();
  let i = 0;
  while (i < line.length) {
    const eq = line.indexOf("=", i);
    if (eq < 0) return null;
    const key = line.slice(i, eq);
    if (!KEY_RE.test(key) || pairs.has(key)) return null;
    i = eq + 1;
    let value = "";
    if (line[i] === '"') {
      for (i++; ; i++) {
        if (i >= line.length) return null;
        let c = line[i];
        if (c === '"') break;
        if (c === "\\") {
          const next = line[i + 1];
          if (next !== '"' && next !== "\\") return null;
          c = next;
          i++;
        }
        value += c;
      }
      i++;
    } else {
      const start = i;
      while (i < line.length && !' "='.includes(line[i])) i++;
      if (i === start) return null;
      value = line.slice(start, i);
    }
    pairs.set(key, value);
    if (i < line.length) {
      if (line[i] !== " ") return null;
      while (line[i] === " ") i++;
    }
  }
  return pairs;
}

/** Returns the Record a line describes, or null if it is not a valid record. */
function parseRecord(line) {
  const pairs = parsePairs(line);
  if (pairs === null) return null;
  const ts = pairs.get("ts");
  const level = LEVELS.indexOf(pairs.get("level"));
  const service = pairs.get("svc");
  const latency = pairs.get("lat");
  const request = pairs.get("req");
  if (ts === undefined || !TS_RE.test(ts)) return null;
  if (level < 0 || service === undefined || !SERVICE_RE.test(service)) return null;
  if (latency === undefined || !NUMBER_RE.test(latency)) return null;
  if (request !== undefined && !REQUEST_RE.test(request)) return null;
  // 15 digits stay below 2^53, so plain numbers hold timestamps exactly.
  return new Record(Number(ts), level, service, Number(latency), pairs.get("msg") ?? "", request ?? null);
}

/** Nearest rank: the smallest value with at least p% of the values at or below it. */
function percentile(sorted, p) {
  const rank = Math.max(1, Math.ceil((p * sorted.length) / 100));
  return sorted[rank - 1];
}

/** Byte order for the ASCII names this program sorts. */
function byName(a, b) {
  if (a < b) return -1;
  return a > b ? 1 : 0;
}

/** Formats total / n rounded half up to two decimals, without float error. */
function mean(total, n) {
  const hundredths = Math.floor((total * 200 + n) / (2 * n));
  const cents = String(hundredths % 100).padStart(2, "0");
  return `${Math.floor(hundredths / 100)}.${cents}`;
}

class ServiceStats {
  constructor() {
    this.latencies = [];
    this.total = 0;
    this.errors = 0;
    this.warnings = 0;
    this.suppressed = 0;
    this.hist = [0, 0, 0, 0];
    this.first = Infinity;
    this.last = -Infinity;
  }

  add(record) {
    this.latencies.push(record.latency);
    this.total += record.latency;
    this.first = Math.min(this.first, record.ts);
    this.last = Math.max(this.last, record.ts);
    const bucket = (record.latency >= 10) + (record.latency >= 100) + (record.latency >= 1000);
    this.hist[bucket]++;
    if (record.level === ERROR) this.errors++;
    if (record.level === WARN) this.warnings++;
  }

  sorted() {
    // The default sort compares numbers as strings.
    return [...this.latencies].sort((a, b) => a - b);
  }

  line(name, percentiles) {
    const sorted = this.sorted();
    const n = sorted.length;
    const parts = [`${name} n=${n} err=${this.errors} warn=${this.warnings}`];
    for (const p of percentiles) parts.push(`p${p}=${percentile(sorted, p)}`);
    parts.push(`max=${sorted[n - 1]}`);
    parts.push(`mean=${mean(this.total, n)}`);
    parts.push(`supp=${this.suppressed}`);
    parts.push(`hist=${this.hist.join("/")}`);
    parts.push(`span=${this.first}-${this.last}`);
    return parts.join(" ");
  }
}

class Settings {
  constructor() {
    this.slow = 1000;
    this.gap = 10;
    this.quiet = 0;
    this.burstCount = 3;
    this.burstSpan = 60;
    this.percentiles = [50, 90, 99];
    this.minLevel = 0;
    this.aliases = new Map();
    this.muted = new Set();
    this.slos = new Map();
  }

  setThreshold(name, args) {
    const values = numbers(args, 1);
    if (values === null) return false;
    this[name] = values[0];
    return true;
  }

  setPercentiles(args) {
    const values = numbers(args, args.length);
    if (values === null || values.length === 0 || values.length > MAX_PERCENTILES) return false;
    for (let i = 0; i < values.length; i++) {
      if (values[i] < 1 || values[i] > 100) return false;
      if (i > 0 && values[i - 1] >= values[i]) return false;
    }
    this.percentiles = values;
    return true;
  }

  setBurst(args) {
    const values = numbers(args, 2);
    if (values === null || values[0] < 1 || values[1] < 1) return false;
    [this.burstCount, this.burstSpan] = values;
    return true;
  }

  setMinLevel(args) {
    const level = args.length === 1 ? LEVELS.indexOf(args[0]) : -1;
    if (level < 0) return false;
    this.minLevel = level;
    return true;
  }

  setAlias(args) {
    if (args.length !== 2 || !args.every((a) => SERVICE_RE.test(a))) return false;
    this.aliases.set(args[0], args[1]);
    return true;
  }

  setMuted(args, muted) {
    if (args.length !== 1 || !SERVICE_RE.test(args[0])) return false;
    if (muted) this.muted.add(args[0]);
    else this.muted.delete(args[0]);
    return true;
  }

  setSlo(args) {
    if (args.length !== 3 || !SERVICE_RE.test(args[0])) return false;
    const values = numbers(args.slice(1), 2);
    if (values === null || values[1] < 1 || values[1] > 100) return false;
    this.slos.set(args[0], { target: values[0], pct: values[1] });
    return true;
  }

  /** Applies a directive; false unless it is known and its arguments are valid. */
  apply(name, args) {
    switch (name) {
      case "slow":
      case "gap":
      case "quiet":
        return this.setThreshold(name, args);
      case "pct":
        return this.setPercentiles(args);
      case "burst":
        return this.setBurst(args);
      case "minlevel":
        return this.setMinLevel(args);
      case "alias":
        return this.setAlias(args);
      case "mute":
      case "unmute":
        return this.setMuted(args, name === "mute");
      case "slo":
        return this.setSlo(args);
      default:
        return false;
    }
  }
}

/** Parses exactly count number arguments, or returns null. */
function numbers(args, count) {
  if (args.length !== count || !args.every((a) => NUMBER_RE.test(a))) return null;
  return args.map(Number);
}

/** Alert and burst state outlives the statistics, so it is kept per service here. */
class Tracker {
  constructor() {
    this.recent = [];
    this.lastAlert = null;
  }

  /** Records an error time; true when it completes a burst. */
  burst(ts, count, span) {
    let drop = 0;
    while (drop < this.recent.length && this.recent[drop] <= ts - span) drop++;
    if (drop > 0) this.recent.splice(0, drop);
    this.recent.push(ts);
    return this.recent.length === count;
  }
}

class Trace {
  constructor() {
    this.count = 0;
    this.first = Infinity;
    this.last = -Infinity;
    this.services = new Set();
    this.failed = false;
  }

  add(record) {
    this.count++;
    this.first = Math.min(this.first, record.ts);
    this.last = Math.max(this.last, record.ts);
    this.services.add(record.service);
    this.failed ||= record.level === ERROR;
  }
}

function quote(message) {
  return `"${message.replace(/[\\"]/g, (c) => "\\" + c)}"`;
}

function getOrCreate(map, key, make) {
  let value = map.get(key);
  if (value === undefined) {
    value = make();
    map.set(key, value);
  }
  return value;
}

class Aggregator {
  constructor() {
    this.settings = new Settings();
    this.stats = new Map();
    this.trackers = new Map();
    this.traces = new Map();
    this.errorCounts = new Map();
    this.levelCounts = [0, 0, 0, 0];
    this.records = 0;
    this.bad = 0;
    this.skipped = 0;
    this.duplicates = 0;
    this.lastTs = null;
    this.previous = null;
    this.out = [];
    this.pending = null;
    this.seenRecord = false;
    this.window = 0;
    this.current = null;
    this.late = 0;
  }

  /** A record line is held back until no continuation line can follow it. */
  completePending() {
    if (this.pending !== null) {
      const record = this.pending;
      this.pending = null;
      this.process(record);
    }
  }

  closeWindow() {
    const start = this.current * this.window;
    this.out.push(`window ${start} ${start + this.window}`);
    this.reportServices();
    this.stats = new Map();
  }

  badLine(number) {
    this.bad++;
    this.out.push(`bad ${number}`);
  }

  feed(line, number) {
    if (BLANK_RE.test(line)) return;
    if (line === this.previous) {
      this.duplicates++;
      return;
    }
    this.previous = line;
    if ((line[0] === " " || line[0] === "\t") && this.pending !== null) {
      const text = line.replace(/^[ \t]+|[ \t]+$/g, "");
      this.pending.message = this.pending.message === "" ? text : `${this.pending.message} | ${text}`;
      return;
    }
    this.completePending();
    if (line.startsWith("#")) {
      this.directive(line, number);
      return;
    }
    const record = parseRecord(line);
    if (record === null) {
      this.badLine(number);
    } else {
      this.seenRecord = true;
      this.pending = record;
    }
  }

  directive(line, number) {
    const [name, ...args] = line.slice(1).split(" ");
    if (name === "window") {
      const values = numbers(args, 1);
      if (values === null || values[0] < 1 || this.window > 0 || this.seenRecord) this.badLine(number);
      else this.window = values[0];
    } else if (name === "checkpoint" && args.length === 0) {
      this.out.push(`checkpoint ${number} n=${this.records} bad=${this.bad}`);
    } else if (!this.settings.apply(name, args)) {
      this.badLine(number);
    }
  }

  process(record) {
    const settings = this.settings;
    record.service = settings.aliases.get(record.service) ?? record.service;
    if (record.level < settings.minLevel) {
      this.skipped++;
      return;
    }
    if (this.window > 0) {
      const index = Math.floor(record.ts / this.window);
      if (this.current !== null && index < this.current) {
        this.late++;
        this.out.push(`late ${record.ts} ${record.service}`);
        return;
      }
      if (this.current !== null && index > this.current) this.closeWindow();
      this.current = index;
    }
    if (settings.quiet > 0 && this.lastTs !== null && record.ts - this.lastTs >= settings.quiet) {
      this.out.push(`quiet ${this.lastTs} ${record.ts}`);
    }
    this.lastTs = record.ts;
    this.records++;
    const stats = getOrCreate(this.stats, record.service, () => new ServiceStats());
    stats.add(record);
    this.levelCounts[record.level]++;
    if (record.request !== null) {
      getOrCreate(this.traces, record.request, () => new Trace()).add(record);
    }
    if (record.latency >= settings.slow) {
      this.out.push(`slow ${record.ts} ${record.service} ${record.latency}`);
    }
    if (record.level === ERROR) this.error(record, stats);
  }

  error(record, stats) {
    const settings = this.settings;
    this.errorCounts.set(record.message, (this.errorCounts.get(record.message) ?? 0) + 1);
    const tracker = getOrCreate(this.trackers, record.service, () => new Tracker());
    if (tracker.burst(record.ts, settings.burstCount, settings.burstSpan)) {
      this.out.push(`burst ${record.ts} ${record.service}`);
    }
    if (settings.muted.has(record.service)) return;
    if (tracker.lastAlert !== null && record.ts < tracker.lastAlert + settings.gap) {
      stats.suppressed++;
      return;
    }
    tracker.lastAlert = record.ts;
    const suffix = record.message === "" ? "" : `: ${record.message}`;
    this.out.push(`alert ${record.ts} ${record.service}${suffix}`);
  }

  reportServices() {
    const names = [...this.stats.keys()].sort(byName);
    for (const name of names) {
      this.out.push(this.stats.get(name).line(name, this.settings.percentiles));
    }
    const slos = [...this.settings.slos.keys()].sort(byName);
    for (const name of slos) {
      const stats = this.stats.get(name);
      if (stats === undefined) continue;
      const { target, pct } = this.settings.slos.get(name);
      const actual = percentile(stats.sorted(), pct);
      const verdict = actual <= target ? "ok" : "breach";
      this.out.push(`slo ${name} p${pct}=${actual} target=${target} ${verdict}`);
    }
  }

  reportTail() {
    const [debug, info, warn, error] = this.levelCounts;
    this.out.push(`levels DEBUG=${debug} INFO=${info} WARN=${warn} ERROR=${error}`);
    const top = [...this.errorCounts].sort((a, b) => b[1] - a[1] || byName(a[0], b[0]));
    for (const [message, count] of top.slice(0, TOP_ERRORS)) {
      this.out.push(`top ${count} ${quote(message)}`);
    }
    const requests = [...this.traces.keys()].sort(byName);
    for (const request of requests) {
      const trace = this.traces.get(request);
      if (trace.count < 2) continue;
      const services = [...trace.services].sort(byName).join(",");
      const status = trace.failed ? "failed" : "ok";
      this.out.push(
        `trace ${request} n=${trace.count} span=${trace.last - trace.first} svc=${services} status=${status}`,
      );
    }
  }

  finish() {
    this.completePending();
    if (this.window === 0) this.reportServices();
    else if (this.current !== null) this.closeWindow();
    this.reportTail();
    const late = this.window > 0 ? ` late=${this.late}` : "";
    this.out.push(
      `total n=${this.records} bad=${this.bad} skipped=${this.skipped} dup=${this.duplicates}${late}`,
    );
    return this.out;
  }
}

function main() {
  const lines = fs.readFileSync(0, "utf8").split("\n");
  // A final newline ends the last line rather than starting another.
  if (lines.length > 0 && lines[lines.length - 1] === "") lines.pop();
  const aggregator = new Aggregator();
  lines.forEach((line, i) => aggregator.feed(line, i + 1));
  const out = aggregator.finish();
  process.stdout.write(out.map((l) => l + "\n").join(""));
}

main();
