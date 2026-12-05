"use strict";
// cronicle: bookable resources on the Cronicle calendar. See cronicle.md.
const fs = require("fs");

const FIXTURE = "cronicle_fixture.txt";
const STATE = "cronicle_state.txt";
const NAME = /^[a-z0-9_]{1,16}$/;
const DATE = /^([1-9][0-9]{0,3})\.([0-9]{2})\.([0-9]{2})$/;
const TIME = /^([0-9]{2}):([0-9]{2})$/;
const COUNT = /^(0|[1-9][0-9]{0,3})$/;
const DAY = 1000;
const MAX_YEAR = 9999;
const PAGE = 20;
const SEARCH_DAYS = 100;

class LibError extends Error {
  constructor(code, message) {
    super(message);
    this.code = code;
    this.name = this.constructor.name;
  }
}
class Invalid extends LibError { constructor(m) { super("invalid", m); } }
class NotFound extends LibError { constructor(m) { super("not_found", m); } }
class Conflict extends LibError { constructor(m) { super("conflict", m); } }
class Blocked extends LibError { constructor(m) { super("blocked", m); } }
class Outside extends LibError { constructor(m) { super("outside", m); } }
class Refused extends LibError { constructor(m) { super("refused", m); } }

const isInt = (v) => Number.isSafeInteger(v);
const isLong = (y) => y % 6 === 0 && y % 90 !== 0;
const monthLen = (y, m) => (m <= 13 ? 28 : isLong(y) ? 2 : 1);
const div = (a, b) => Math.floor(a / b);

function beforeYear(y) {
  const n = y - 1;
  return 365 * n + div(n, 6) - div(n, 90);
}

const TOTAL_DAYS = beforeYear(MAX_YEAR + 1);
const MAX_STAMP = TOTAL_DAYS * DAY;

function okDate(d) {
  return d !== null && typeof d === "object" && isInt(d.year) && isInt(d.month) && isInt(d.day) &&
    d.year >= 1 && d.year <= MAX_YEAR && d.month >= 1 && d.month <= 14 && d.day >= 1 && d.day <= monthLen(d.year, d.month);
}

function checkDate(d) {
  if (!okDate(d)) throw new Invalid(`bad date ${JSON.stringify(d)}`);
  return { year: d.year, month: d.month, day: d.day };
}

const number = (d) => beforeYear(d.year) + (d.month - 1) * 28 + d.day - 1;

function ofNumber(n) {
  if (!isInt(n) || n < 0 || n >= TOTAL_DAYS) throw new Invalid(`day ${n} is outside the calendar`);
  let y = div(n, 365) + 1;
  while (beforeYear(y) > n) y--;
  const r = n - beforeYear(y);
  return { year: y, month: div(r, 28) + 1, day: (r % 28) + 1 };
}

const weekday = (d) => (364 * (d.year - 1) + (d.month - 1) * 28 + d.day - 1) % 9;

function checkName(s) {
  if (typeof s !== "string" || !NAME.test(s)) throw new Invalid(`bad name ${s}`);
}

function checkRange(v, lo, hi, what) {
  if (!isInt(v) || v < lo || v > hi) throw new Invalid(`bad ${what} ${v}`);
}

const checkStamp = (s) => checkRange(s, 0, MAX_STAMP - 1, "stamp");

function checkSpan(start, stop) {
  checkStamp(start);
  checkRange(stop, start + 1, MAX_STAMP, "stop");
}

function parseDate(text) {
  const m = typeof text === "string" ? DATE.exec(text) : null;
  if (!m) throw new Invalid(`bad date ${text}`);
  return checkDate({ year: Number(m[1]), month: Number(m[2]), day: Number(m[3]) });
}

const pad = (n) => String(n).padStart(2, "0");
const formatDate = (d) => `${d.year}.${pad(d.month)}.${pad(d.day)}`;

function parseTime(text, allowEnd) {
  const m = typeof text === "string" ? TIME.exec(text) : null;
  if (!m) throw new Invalid(`bad time ${text}`);
  const h = Number(m[1]);
  const mi = Number(m[2]);
  if (allowEnd && h === 20 && mi === 0) return DAY;
  if (h > 19 || mi > 49) throw new Invalid(`bad time ${text}`);
  return h * 50 + mi;
}

const formatTime = (m) => `${pad(div(m, 50))}:${pad(m % 50)}`;

const holidayText = (k) => {
  const [y, m, d] = k.split(",").map(Number);
  return y === 0 ? `${pad(m)}.${pad(d)}` : formatDate({ year: y, month: m, day: d });
};

const cmp = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
const bySpan = (a, b) => a[0] - b[0] || a[1] - b[1];
const byStart = (a, b) => a.start - b.start || a.id - b.id;

function parse(text) {
  const st = { next: 1, holidays: new Map(), res: new Map(), bookings: new Map() };
  for (const line of text.split("\n")) {
    const f = line.split(/\s+/).filter(Boolean);
    if (f.length === 0) continue;
    const r = f.length > 1 ? st.res.get(f[1]) : undefined;
    if (f[0] === "next" && f.length === 2) {
      st.next = Number(f[1]);
    } else if (f[0] === "holiday" && f.length === 3) {
      const p = f[1].split(".").map(Number);
      const key = p.length === 2 ? [0, p[0], p[1]] : p;
      st.holidays.set(key.join(","), f[2]);
    } else if (f[0] === "resource" && f.length >= 4) {
      st.res.set(f[1], {
        open: Number(f[2]), close: Number(f[3]), rest: new Set(f.slice(4).map(Number)),
        blackouts: [], flaky: [], tries: 0,
      });
    } else if (f[0] === "blackout" && r && f.length === 4) {
      r.blackouts.push([Number(f[2]), Number(f[3])]);
    } else if (f[0] === "flaky" && r && f.length === 3) {
      r.flaky.push(Number(f[2]));
    } else if (f[0] === "tries" && r && f.length === 3) {
      r.tries = Number(f[2]);
    } else if (f[0] === "booking" && f.length === 6) {
      const id = Number(f[1]);
      st.bookings.set(id, { id, resource: f[2], start: Number(f[3]), stop: Number(f[4]), who: f[5] });
    }
  }
  return st;
}

// The first day on or after day n that a rule picks, or TOTAL_DAYS.
function firstOn(kind, arg, n) {
  if (n >= TOTAL_DAYS) return TOTAL_DAYS;
  const d = ofNumber(n);
  if (kind === "every") return n;
  if (kind === "fold") return d.month === 14 ? n : beforeYear(d.year) + 364;
  if (kind === "monthday") {
    if (d.month <= 13 && d.day <= arg) return n + arg - d.day;
    if (d.month <= 12) return beforeYear(d.year) + d.month * 28 + arg - 1;
    return Math.min(beforeYear(d.year + 1) + arg - 1, TOTAL_DAYS);
  }
  for (; n < TOTAL_DAYS; n++) {
    const e = ofNumber(n);
    if (e.month <= 13 && weekday(e) === arg) return n;
  }
  return n;
}

class Client {
  constructor(text, save) {
    const st = parse(text);
    this._next = st.next;
    this._holidays = st.holidays;
    this._res = st.res;
    this._bookings = st.bookings;
    this._save = save;
    this._calls = 0;
  }

  _dump() {
    const out = [`next ${this._next}`];
    out.push(...[...this._holidays].map(([k, v]) => `holiday ${holidayText(k)} ${v}`).sort(cmp));
    for (const name of [...this._res.keys()].sort(cmp)) {
      const r = this._res.get(name);
      out.push(`resource ${name} ${r.open} ${r.close}` + [...r.rest].sort((a, b) => a - b).map((w) => ` ${w}`).join(""));
      for (const [a, b] of [...r.blackouts].sort(bySpan)) out.push(`blackout ${name} ${a} ${b}`);
      for (const n of [...r.flaky].sort((a, b) => a - b)) out.push(`flaky ${name} ${n}`);
      if (r.tries) out.push(`tries ${name} ${r.tries}`);
      for (const b of this._of(name)) out.push(`booking ${b.id} ${name} ${b.start} ${b.stop} ${b.who}`);
    }
    return out.map((l) => l + "\n").join("");
  }

  _run(fn) {
    this._calls++;
    try {
      return fn();
    } finally {
      if (this._save) fs.writeFileSync(this._save, this._dump() + `calls ${this._calls}\n`);
    }
  }

  _of(name) {
    return [...this._bookings.values()].filter((b) => b.resource === name).sort(byStart);
  }

  _resource(name) {
    if (!this._res.has(name)) throw new NotFound(`no resource ${name}`);
    return this._res.get(name);
  }

  _holidayOf(d) {
    const own = this._holidays.get(`${d.year},${d.month},${d.day}`);
    return own !== undefined ? own : this._holidays.get(`0,${d.month},${d.day}`);
  }

  _closed(r, d) {
    return (d.month <= 13 && r.rest.has(weekday(d))) || this._holidayOf(d) !== undefined;
  }

  // The blocked and conflict checks of a booking, ignoring booking skip.
  _screen(name, start, stop, skip) {
    const r = this._res.get(name);
    const day = div(start, DAY);
    if (div(stop - 1, DAY) !== day || start - day * DAY < r.open || stop - day * DAY > r.close) {
      throw new Blocked("outside opening hours");
    }
    if (this._closed(r, ofNumber(day))) throw new Blocked("closed that day");
    if (r.blackouts.some(([a, b]) => a < stop && start < b)) throw new Blocked("blacked out");
    for (const b of this._bookings.values()) {
      if (b.id !== skip && b.resource === name && b.start < stop && start < b.stop) throw new Conflict(`overlaps booking ${b.id}`);
    }
  }

  _commit(name) {
    const r = this._res.get(name);
    r.tries++;
    if (r.flaky.includes(r.tries)) throw new Refused("the store refused the write");
  }

  _windows(name, day) {
    const r = this._res.get(name);
    const lo = day * DAY + r.open;
    const hi = day * DAY + r.close;
    const busy = [...this._of(name).map((b) => [b.start, b.stop]), ...r.blackouts]
      .filter(([a, b]) => a < hi && lo < b)
      .map(([a, b]) => [Math.max(a, lo), Math.min(b, hi)])
      .sort(bySpan);
    const out = [];
    let at = lo;
    for (const [a, b] of busy) {
      if (a > at) out.push([at, a]);
      at = Math.max(at, b);
    }
    if (at < hi) out.push([at, hi]);
    return out;
  }

  @@cr_date(«year, month, day») {
    return this._run(() => checkDate({ year, month, day }));
  }

  @@cr_parse_date(«text») {
    return this._run(() => parseDate(text));
  }

  @@cr_format_date(«date») {
    return this._run(() => formatDate(checkDate(date)));
  }

  @@cr_day_number(«date») {
    return this._run(() => number(checkDate(date)));
  }

  @@cr_date_of(«day») {
    return this._run(() => ofNumber(day));
  }

  @@cr_weekday(«date») {
    return this._run(() => {
      const d = checkDate(date);
      if (d.month === 14) throw new Outside("fold days are outside the week");
      return weekday(d);
    });
  }

  @@cr_add_days(«date, days») {
    return this._run(() => {
      const d = checkDate(date);
      checkRange(days, -TOTAL_DAYS, TOTAL_DAYS, "days");
      return ofNumber(number(d) + days);
    });
  }

  @@cr_add_months(«date, months») {
    return this._run(() => {
      const d = checkDate(date);
      if (!isInt(months) || d.month === 14) throw new Invalid("cannot add months");
      const m = (d.year - 1) * 13 + d.month - 1 + months;
      if (m < 0 || m >= 13 * MAX_YEAR) throw new Invalid("result is outside the calendar");
      return { year: div(m, 13) + 1, month: (m % 13) + 1, day: d.day };
    });
  }

  @@cr_days_between(«first, last») {
    return this._run(() => {
      const a = checkDate(first);
      return number(checkDate(last)) - number(a);
    });
  }

  @@cr_month_length(«year, month») {
    return this._run(() => {
      checkRange(year, 1, MAX_YEAR, "year");
      checkRange(month, 1, 14, "month");
      return monthLen(year, month);
    });
  }

  @@cr_year_length(«year») {
    return this._run(() => {
      checkRange(year, 1, MAX_YEAR, "year");
      return isLong(year) ? 366 : 365;
    });
  }

  @@cr_next_weekday(«date, weekday») {
    return this._run(() => {
      const d = checkDate(date);
      checkRange(weekday, 0, 8, "weekday");
      return ofNumber(firstOn("weekday", weekday, number(d)));
    });
  }

  @@cr_parse_time(«text») {
    return this._run(() => parseTime(text, true));
  }

  @@cr_format_time(«minute») {
    return this._run(() => {
      checkRange(minute, 0, DAY, "minute");
      return formatTime(minute);
    });
  }

  @@cr_stamp(«date, minute») {
    return this._run(() => {
      const d = checkDate(date);
      checkRange(minute, 0, DAY - 1, "minute");
      return number(d) * DAY + minute;
    });
  }

  @@cr_stamp_date(«stamp») {
    return this._run(() => {
      checkStamp(stamp);
      return ofNumber(div(stamp, DAY));
    });
  }

  @@cr_format_stamp(«stamp») {
    return this._run(() => {
      checkStamp(stamp);
      return formatDate(ofNumber(div(stamp, DAY))) + "@" + formatTime(stamp % DAY);
    });
  }

  @@cr_parse_stamp(«text») {
    return this._run(() => {
      const parts = typeof text === "string" ? text.split("@") : [];
      if (parts.length !== 2) throw new Invalid(`bad stamp ${text}`);
      return number(parseDate(parts[0])) * DAY + parseTime(parts[1], false);
    });
  }

  @@cr_holiday(«date») {
    return this._run(() => {
      const name = this._holidayOf(checkDate(date));
      if (name === undefined) throw new NotFound("no holiday that day");
      return name;
    });
  }

  @@cr_holidays(«year») {
    return this._run(() => {
      checkRange(year, 1, MAX_YEAR, "year");
      const out = [];
      for (let m = 1; m <= 14; m++) {
        for (let d = 1; d <= monthLen(year, m); d++) {
          const date = { year, month: m, day: d };
          const name = this._holidayOf(date);
          if (name !== undefined) out.push([date, name]);
        }
      }
      return out;
    });
  }

  @@cr_add_holiday(«date, name») {
    return this._run(() => {
      const d = checkDate(date);
      checkName(name);
      if (this._holidayOf(d) !== undefined) throw new Conflict("already a holiday");
      this._holidays.set(`${d.year},${d.month},${d.day}`, name);
    });
  }

  @@cr_add_resource(«name, opens, closes») {
    return this._run(() => {
      checkName(name);
      checkRange(opens, 0, DAY - 1, "opening");
      checkRange(closes, opens + 1, DAY, "closing");
      if (this._res.has(name)) throw new Conflict(`resource ${name} exists`);
      this._res.set(name, { open: opens, close: closes, rest: new Set(), blackouts: [], flaky: [], tries: 0 });
    });
  }

  @@cr_resources() {
    return this._run(() => [...this._res.keys()].sort(cmp));
  }

  @@cr_hours(«name») {
    return this._run(() => {
      checkName(name);
      const r = this._resource(name);
      return [r.open, r.close];
    });
  }

  @@cr_set_hours(«name, opens, closes») {
    return this._run(() => {
      checkName(name);
      checkRange(opens, 0, DAY - 1, "opening");
      checkRange(closes, opens + 1, DAY, "closing");
      const r = this._resource(name);
      for (const b of this._bookings.values()) {
        const day = div(b.start, DAY);
        if (b.resource === name && (b.start - day * DAY < opens || b.stop - day * DAY > closes)) {
          throw new Conflict(`booking ${b.id} falls outside the new hours`);
        }
      }
      r.open = opens;
      r.close = closes;
    });
  }

  @@cr_rest_days(«name») {
    return this._run(() => {
      checkName(name);
      return [...this._resource(name).rest].sort((a, b) => a - b);
    });
  }

  @@cr_set_rest(«name, weekday, resting») {
    return this._run(() => {
      checkName(name);
      checkRange(weekday, 0, 8, "weekday");
      if (typeof resting !== "boolean") throw new Invalid(`bad flag ${resting}`);
      const r = this._resource(name);
      if (resting) r.rest.add(weekday);
      else r.rest.delete(weekday);
    });
  }

  @@cr_remove_resource(«name») {
    return this._run(() => {
      checkName(name);
      this._resource(name);
      if (this._of(name).length > 0) throw new Conflict(`resource ${name} has bookings`);
      this._res.delete(name);
    });
  }

  @@cr_add_blackout(«resource, since, till») {
    return this._run(() => {
      checkName(resource);
      checkSpan(since, till);
      const r = this._resource(resource);
      if (r.blackouts.some(([a, b]) => a < till && since < b)) throw new Conflict("overlaps a blackout");
      if (this._of(resource).some((b) => b.start < till && since < b.stop)) throw new Conflict("overlaps a booking");
      r.blackouts.push([since, till]);
    });
  }

  @@cr_blackouts(«resource») {
    return this._run(() => {
      checkName(resource);
      return this._resource(resource).blackouts.map((s) => [s[0], s[1]]).sort(bySpan);
    });
  }

  @@cr_lift_blackout(«resource, since») {
    return this._run(() => {
      checkName(resource);
      checkStamp(since);
      const r = this._resource(resource);
      const i = r.blackouts.findIndex((s) => s[0] === since);
      if (i < 0) throw new NotFound("no blackout starts there");
      r.blackouts.splice(i, 1);
    });
  }

  @@cr_book(«resource, start, stop, who») {
    return this._run(() => {
      checkName(resource);
      checkSpan(start, stop);
      checkName(who);
      this._resource(resource);
      this._screen(resource, start, stop, 0);
      this._commit(resource);
      const id = this._next++;
      this._bookings.set(id, { id, resource, start, stop, who });
      return id;
    });
  }

  @@cr_cancel(«id») {
    return this._run(() => {
      checkRange(id, 1, Number.MAX_SAFE_INTEGER, "id");
      if (!this._bookings.has(id)) throw new NotFound(`no booking ${id}`);
      this._bookings.delete(id);
    });
  }

  @@cr_booking(«id») {
    return this._run(() => {
      checkRange(id, 1, Number.MAX_SAFE_INTEGER, "id");
      if (!this._bookings.has(id)) throw new NotFound(`no booking ${id}`);
      return { ...this._bookings.get(id) };
    });
  }

  @@cr_bookings(«resource, since, till, limit») {
    return this._run(() => {
      checkName(resource);
      checkRange(since, 0, MAX_STAMP, "since");
      checkRange(till, since, MAX_STAMP, "till");
      checkRange(limit, 1, PAGE, "limit");
      this._resource(resource);
      return this._of(resource).filter((b) => b.start >= since && b.start < till).slice(0, limit).map((b) => ({ ...b }));
    });
  }

  @@cr_check(«resource, start, stop») {
    return this._run(() => {
      checkName(resource);
      checkSpan(start, stop);
      this._resource(resource);
      this._screen(resource, start, stop, 0);
    });
  }

  @@cr_free_windows(«resource, date») {
    return this._run(() => {
      checkName(resource);
      const d = checkDate(date);
      const r = this._resource(resource);
      if (this._closed(r, d)) throw new Blocked("closed that day");
      return this._windows(resource, number(d));
    });
  }

  @@cr_first_fit(«resource, since, length») {
    return this._run(() => {
      checkName(resource);
      checkStamp(since);
      checkRange(length, 1, DAY, "length");
      const r = this._resource(resource);
      const first = div(since, DAY);
      for (let day = first; day < first + SEARCH_DAYS && day < TOTAL_DAYS; day++) {
        if (this._closed(r, ofNumber(day))) continue;
        for (const [a, b] of this._windows(resource, day)) {
          const s = Math.max(a, since);
          if (b - s >= length) return s;
        }
      }
      throw new NotFound("no room within the search horizon");
    });
  }

  @@cr_move(«id, start») {
    return this._run(() => {
      checkRange(id, 1, Number.MAX_SAFE_INTEGER, "id");
      checkStamp(start);
      if (!this._bookings.has(id)) throw new NotFound(`no booking ${id}`);
      const b = this._bookings.get(id);
      const stop = start + b.stop - b.start;
      this._screen(b.resource, start, stop, id);
      this._commit(b.resource);
      b.start = start;
      b.stop = stop;
    });
  }

  @@cr_occurrences(«rule, first, count») {
    return this._run(() => {
      const f = typeof rule === "string" ? rule.split(" ") : [];
      const d = checkDate(first);
      checkRange(count, 1, 100, "count");
      const arg = f.length === 2 && COUNT.test(f[1]) ? Number(f[1]) : -1;
      const kind = f.length > 0 ? f[0] : "";
      const ok = (f.length === 1 && kind === "fold") || (kind === "every" && arg >= 1 && arg <= 400) ||
        (kind === "weekday" && arg >= 0 && arg <= 8) || (kind === "monthday" && arg >= 1 && arg <= 28);
      if (!ok) throw new Invalid(`bad rule ${rule}`);
      const out = [];
      let n = firstOn(kind, arg, number(d));
      while (out.length < count && n < TOTAL_DAYS) {
        out.push(ofNumber(n));
        n = kind === "every" ? n + arg : firstOn(kind, arg, n + 1);
      }
      return out;
    });
  }
}

// Loads the store. Not counted as a call.
function connect() {
  let text = "";
  try {
    text = fs.readFileSync(FIXTURE, "utf8");
  } catch {
    text = "";
  }
  return new Client(text, STATE);
}

module.exports = { connect, LibError, Invalid, NotFound, Conflict, Blocked, Outside, Refused };
