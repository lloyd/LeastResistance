"use strict";
const fs = require("fs");
const cronicle = require("./cronicle");
const kvtape = require("./kvtape");
const quant = require("./quant");

const PAGE = 100;
const BOOKINGS = 20;
const TRIES = 3;
const AHEAD = 100000;

// Ends a machine line with the kind of the failure.
class Failed extends Error {
  constructor(kind) {
    super(kind);
    this.kind = kind;
  }
}

// Rethrows anything that is not a failure of one of the libraries.
function libraryKind(e) {
  if (e instanceof quant.LibError || e instanceof cronicle.LibError || e instanceof kvtape.LibError) return e.code;
  throw e;
}

class Fleet {
  constructor(tape) {
    this.meters = quant.connect();
    this.calendar = cronicle.connect();
    this.tapes = kvtape.connect();
    this.tape = tape;
    this.now = 0;
    this.held = new Map();
    this.out = [];
    this.counts = { checked: 0, due: 0, booked: 0, adopted: 0, serviced: 0, retired: 0 };
  }

  say(text) {
    this.out.push(text);
  }

  key(name) {
    try {
      return this.tapes.@@get(«this.tape, name»);
    } catch (e) {
      if (e instanceof kvtape.NotFound) return null;
      throw e;
    }
  }

  // The resource's bookings from now on, read once per run, or the kind of
  // the failure that stopped the read.
  bookings(resource) {
    if (!this.held.has(resource)) {
      const got = [];
      let since = this.now;
      try {
        for (;;) {
          const page = this.calendar.@@cr_bookings(«resource, since, this.now + AHEAD, BOOKINGS»);
          got.push(...page);
          if (page.length < BOOKINGS) break;
          since = page[page.length - 1].start + 1;
        }
        this.held.set(resource, got);
      } catch (e) {
        this.held.set(resource, libraryKind(e));
      }
    }
    return this.held.get(resource);
  }

  // The sum of the readings from start on, and how many were odd.
  usage(series, from, unit) {
    let total = new quant.Quantity(0, unit);
    let odd = 0;
    let start = from;
    for (;;) {
      let page;
      try {
        page = this.meters.@@qu_readings(«series, start, PAGE»);
      } catch (e) {
        if (e instanceof quant.NotFound) return [total, odd];
        throw e;
      }
      for (const reading of page) {
        try {
          total = this.meters.@@qu_add(«total, reading»);
          continue;
        } catch (e) {
          if (e instanceof quant.Overflow) {
            odd++;
            continue;
          }
          if (!(e instanceof quant.Inexact)) throw e;
        }
        try {
          const finer = this.meters.@@qu_convert(«total, reading.unit, "exact"»);
          total = this.meters.@@qu_add(«finer, reading»);
        } catch (e) {
          if (!(e instanceof quant.Inexact) && !(e instanceof quant.Overflow)) throw e;
          odd++;
        }
      }
      if (page.length < PAGE) return [total, odd];
      start += page.length;
    }
  }

  // Runs a register write, retrying busy; returns the kind it failed with
  // for good, or null.
  retried(write) {
    for (let attempt = 1; attempt <= TRIES; attempt++) {
      try {
        write();
        return null;
      } catch (e) {
        if (!(e instanceof quant.Busy)) return libraryKind(e);
      }
    }
    return "busy";
  }

  serviced(name, series) {
    let length = 0;
    try {
      length = this.meters.@@qu_series_length(«series»);
    } catch (e) {
      if (!(e instanceof quant.NotFound)) throw e;
    }
    this.tapes.@@put(«this.tape, `from:${name}`, length»);
    this.tapes.@@remove(«this.tape, `job:${name}`»);
    return length;
  }

  book(name, resource, length) {
    const held = this.bookings(resource);
    if (typeof held === "string") return `unbooked ${held}`;
    const mine = held.find((b) => b.who === name);
    if (mine) {
      this.tapes.@@put(«this.tape, `job:${name}`, mine.id»);
      this.counts.adopted++;
      return `adopted ${mine.id}`;
    }
    let start;
    try {
      start = this.calendar.@@cr_first_fit(«resource, this.now, length»);
    } catch (e) {
      if (e instanceof cronicle.NotFound) return "unbooked full";
      return `unbooked ${libraryKind(e)}`;
    }
    const stop = start + length;
    let id = null;
    for (let attempt = 1; id === null; attempt++) {
      try {
        id = this.calendar.@@cr_book(«resource, start, stop, name»);
      } catch (e) {
        if (!(e instanceof cronicle.Refused)) return `unbooked ${libraryKind(e)}`;
        if (attempt === TRIES) return "unbooked refused";
      }
    }
    held.push({ id, resource, start, stop, who: name });
    this.tapes.@@put(«this.tape, `job:${name}`, id»);
    this.counts.booked++;
    return `booked ${id}`;
  }

  machine(name, series, resource, amount, unit, length) {
    let interval;
    let start;
    let job;
    try {
      interval = this.meters.@@qu_make(«amount, unit»);
      start = this.key(`from:${name}`) ?? 0;
      job = this.key(`job:${name}`);
    } catch (e) {
      throw new Failed(libraryKind(e));
    }
    if (job !== null) {
      let booking = null;
      try {
        booking = this.calendar.@@cr_booking(«job»);
      } catch (e) {
        if (!(e instanceof cronicle.NotFound)) throw e;
        this.tapes.@@remove(«this.tape, `job:${name}`»);
        job = null;
      }
      if (booking !== null && booking.stop <= this.now) {
        start = this.serviced(name, series);
        this.say(`${name}: serviced ${job}`);
        this.counts.serviced++;
        job = null;
      }
    }
    let total;
    let odd;
    try {
      [total, odd] = this.usage(series, start, interval.unit);
    } catch (e) {
      throw new Failed(libraryKind(e));
    }
    const due = this.meters.@@qu_compare(«total, interval») >= 0;
    const register = `use_${name}`;
    const unsaved = this.retried(() => this.meters.@@qu_store(«register, total»));
    let status;
    if (job !== null) {
      status = `waiting ${job}`;
    } else if (!due) {
      status = "ok";
    } else {
      this.counts.due++;
      status = this.book(name, resource, length);
    }
    this.counts.checked++;
    let text = `${status} ${total.amount} ${total.unit} of ${interval.amount} ${interval.unit}`;
    if (odd > 0) text += ` odd ${odd}`;
    if (unsaved !== null) text += ` unsaved ${unsaved}`;
    return text;
  }

  retire(name) {
    let job;
    try {
      job = this.key(`job:${name}`);
    } catch (e) {
      throw new Failed(libraryKind(e));
    }
    let text = "retired";
    if (job !== null) {
      try {
        this.calendar.@@cr_cancel(«job»);
        text += ` cancelled ${job}`;
      } catch (e) {
        if (!(e instanceof cronicle.NotFound)) throw e;
      }
      for (const [resource, held] of this.held) {
        if (typeof held !== "string") this.held.set(resource, held.filter((b) => b.id !== job));
      }
      this.tapes.@@remove(«this.tape, `job:${name}`»);
    }
    try {
      this.tapes.@@remove(«this.tape, `from:${name}`»);
    } catch (e) {
      if (!(e instanceof kvtape.NotFound)) throw e;
    }
    const register = `use_${name}`;
    const unsaved = this.retried(() => {
      try {
        this.meters.@@qu_clear(«register»);
      } catch (e) {
        if (!(e instanceof quant.NotFound)) throw e;
      }
    });
    if (unsaved !== null) text += ` unsaved ${unsaved}`;
    this.counts.retired++;
    return text;
  }

  run(today, rows) {
    try {
      try {
        this.tapes.@@open(«this.tape»);
      } catch (e) {
        if (!(e instanceof kvtape.NotFound)) throw e;
        this.tapes.@@create(«this.tape»);
      }
    } catch (e) {
      this.say(`tape: ${libraryKind(e)}`);
      return;
    }
    try {
      const date = this.calendar.@@cr_parse_date(«today»);
      this.now = this.calendar.@@cr_day_number(«date») * 1000;
    } catch (e) {
      this.say(`today: ${libraryKind(e)}`);
      return;
    }
    for (const f of rows) {
      let text;
      try {
        text = f[0] === "machine"
          ? this.machine(f[1], f[2], f[3], Number(f[4]), f[5], Number(f[6]))
          : this.retire(f[1]);
      } catch (e) {
        if (!(e instanceof Failed)) throw e;
        text = e.kind;
      }
      this.say(`${f[1]}: ${text}`);
    }
    const records = this.tapes.@@records(«this.tape»);
    if (records > 2 * this.tapes.@@size(«this.tape»)) {
      this.say(`compacted ${this.tapes.@@compact(«this.tape»)}`);
    }
    const n = this.counts;
    this.say(`checked ${n.checked} due ${n.due} booked ${n.booked} adopted ${n.adopted} ` +
      `serviced ${n.serviced} retired ${n.retired}`);
  }
}

const rows = fs.readFileSync(0, "utf8").split("\n").map((l) => l.split(/\s+/).filter((w) => w)).filter((f) => f.length);
const fleet = new Fleet(rows[0][1]);
fleet.run(rows[1][1], rows.slice(2));
process.stdout.write(fleet.out.map((l) => l + "\n").join(""));
