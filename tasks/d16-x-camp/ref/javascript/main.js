"use strict";
const cronicle = require("./cronicle");
const ledger = require("./ledger");
const liftlog = require("./liftlog");

const PAGE = 50;
const BATCH = 50;
const BOOKINGS = 20;
const TRIES = 3;
const INCOME = "income:camp";

// Makes liftlog calls with a token, riding out the rate limit and expired tokens.
class Session {
  constructor(site, handle, password) {
    this.site = site;
    this.handle = handle;
    this.password = password;
    this.token = site.@@ll_login(«handle, password»);
  }

  call(fn) {
    for (;;) {
      try {
        return fn(this.token);
      } catch (e) {
        if (e instanceof liftlog.RateLimited) {
          this.pause();
        } else if (e instanceof liftlog.Expired) {
          this.token = this.site.@@ll_login(«this.handle, this.password»);
        } else {
          throw e;
        }
      }
    }
  }

  pause() {
    const ticks = this.call((token) => this.site.@@ll_retry_after(«token»));
    if (ticks > 0) this.call((token) => this.site.@@ll_wait(«token, ticks»));
  }

  // All items of a paged list; page(token, cursor) reads one page.
  every(page) {
    const items = [];
    let cursor = "";
    for (;;) {
      const at = cursor;
      const [got, next] = this.call((token) => page(token, at));
      items.push(...got);
      cursor = next;
      if (!cursor) return items;
    }
  }
}

// Ends booking with the kind it failed with.
class Unbooked extends Error {
  constructor(why) {
    super(why);
    this.why = why;
  }
}

function kindOf(e, lib) {
  if (!(e instanceof lib.LibError)) throw e;
  return e.code;
}

class Camp {
  constructor(cfg) {
    this.site = liftlog.connect();
    this.cal = cronicle.connect();
    this.books = ledger.connect();
    this.cfg = cfg;
    [this.camp, , this.currency] = cfg.camp;
    this.date = Number(cfg.camp[1]);
    this.days = Number(cfg.days[0]);
    this.length = Number(cfg.length[0]);
    this.threshold = Number(cfg.cutoff[1]);
    this.tracks = {};
    for (const level of ["heavy", "light"]) {
      const [resource, sessions, fee] = cfg[level];
      this.tracks[level] = { resource, sessions: Number(sessions), fee: Number(fee), held: null, failure: null };
    }
    this.billed = 0;
    this.booked = 0;
    this.total = 0;
  }

  // Logs in and resolves the club, the lift and the first day; the line to
  // print when one of them fails, else null.
  setup() {
    const [handle, password] = this.cfg.coach;
    try {
      this.s = new Session(this.site, handle, password);
    } catch (e) {
      return `coach: ${kindOf(e, liftlog)}`;
    }
    const { s, site } = this;
    const me = s.call((token) => site.@@ll_whoami(«token»));
    let club;
    try {
      club = s.call((token) => site.@@ll_club_find(«token, this.cfg.club[0]»));
    } catch (e) {
      return `club: ${kindOf(e, liftlog)}`;
    }
    try {
      this.exercise = s.call((token) => site.@@ll_exercise_find(«token, this.cfg.cutoff[0]»)).id;
    } catch (e) {
      return `lift: ${kindOf(e, liftlog)}`;
    }
    try {
      const first = this.cal.@@cr_parse_date(«this.cfg.start[0]»);
      this.first = this.cal.@@cr_day_number(«first»);
    } catch (e) {
      return `start: ${kindOf(e, cronicle)}`;
    }
    const members = s.every((token, cursor) => site.@@ll_club_members(«token, club.id, cursor, PAGE»));
    const ids = members.map((m) => m.athlete).filter((id) => id !== me);
    this.attendees = [];
    for (let i = 0; i < ids.length; i += BATCH) {
      const chunk = ids.slice(i, i + BATCH);
      this.attendees.push(...s.call((token) => site.@@ll_athletes_get_many(«token, chunk»)));
    }
    return null;
  }

  // Every camp booking on the track's resource, read once per run.
  held(track) {
    if (track.held === null && track.failure === null) {
      let since = this.first * 1000;
      const till = (this.first + this.days) * 1000;
      track.held = [];
      try {
        for (;;) {
          const page = this.cal.@@cr_bookings(«track.resource, since, till, BOOKINGS»);
          track.held.push(...page);
          if (page.length < BOOKINGS) break;
          since = page[page.length - 1].start + 1;
        }
      } catch (e) {
        track.failure = kindOf(e, cronicle);
        track.held = null;
      }
    }
    return track.held;
  }

  // Books the next session at or after since: its id and start.
  bookOne(track, handle, since) {
    let start;
    try {
      start = this.cal.@@cr_first_fit(«track.resource, since, this.length»);
    } catch (e) {
      const why = kindOf(e, cronicle);
      throw new Unbooked(why === "not_found" ? "full" : why);
    }
    if (Math.floor(start / 1000) >= this.first + this.days) throw new Unbooked("full");
    const stop = start + this.length;
    for (let refused = 0; ; ) {
      try {
        return [this.cal.@@cr_book(«track.resource, start, stop, handle»), start];
      } catch (e) {
        const why = kindOf(e, cronicle);
        if (why !== "refused" || ++refused === TRIES) throw new Unbooked(why);
      }
    }
  }

  // Books sessions until the athlete holds the track's count; the kind of
  // the failure that stopped it, or null.
  book(track, handle, mine) {
    let since = this.first * 1000;
    if (mine.length > 0) since = (Math.floor(mine[mine.length - 1][1] / 1000) + 1) * 1000;
    try {
      while (mine.length < track.sessions) {
        const got = this.bookOne(track, handle, since);
        mine.push(got);
        since = (Math.floor(got[1] / 1000) + 1) * 1000;
      }
    } catch (e) {
      if (!(e instanceof Unbooked)) throw e;
      return e.why;
    }
    return null;
  }

  release(mine) {
    for (const [booking] of mine) this.cal.@@cr_cancel(«booking»);
  }

  // The entry's sequence number, or the kind of the failure as a string.
  bill(account, key, amount) {
    const { books } = this;
    const draft = books.@@lg_new_draft(«"camp"»);
    let why = "retryable";
    try {
      books.@@lg_draft_add(«draft, account, amount»);
      books.@@lg_draft_add(«draft, INCOME, -amount»);
      for (let n = 0; n < TRIES; n++) {
        try {
          return books.@@lg_post(«draft, key, this.date»);
        } catch (e) {
          if (!(e instanceof ledger.Retryable)) throw e;
        }
      }
      // A retryable failure may hide a commit, and only the key can tell.
      try {
        return books.@@lg_entry_by_key(«key»);
      } catch (e) {
        if (!(e instanceof ledger.NotFound)) throw e;
      }
    } catch (e) {
      why = kindOf(e, ledger);
    }
    books.@@lg_draft_discard(«draft»);
    return why;
  }

  athlete(a) {
    const { books, site } = this;
    const key = `camp:${this.camp}:${a.handle}`;
    try {
      return `billed ${books.@@lg_entry_by_key(«key»)}`;
    } catch (e) {
      const why = kindOf(e, ledger);
      if (why !== "not_found") return why;
    }
    let level = "light";
    try {
      const record = this.s.call((token) => site.@@ll_record_find(«token, a.id, this.exercise»));
      if (record.grams >= this.threshold) level = "heavy";
    } catch (e) {
      const why = kindOf(e, liftlog);
      if (why === "denied") return "hidden";
      if (why !== "not_found") throw e;
    }
    const track = this.tracks[level];
    const account = `receivable:${a.handle}`;
    try {
      if (!books.@@lg_account_exists(«account»)) books.@@lg_open_account(«account, "asset", this.currency»);
    } catch (e) {
      return kindOf(e, ledger);
    }
    const held = this.held(track);
    if (held === null) return `unbooked ${track.failure}`;
    const mine = held.filter((b) => b.who === a.handle).map((b) => [b.id, b.start]);
    const before = mine.length;
    const why = this.book(track, a.handle, mine);
    if (why !== null) {
      this.release(mine);
      return `unbooked ${why}`;
    }
    const amount = track.sessions * track.fee;
    const seq = this.bill(account, key, amount);
    if (typeof seq === "string") {
      this.release(mine);
      return `unbilled ${seq}`;
    }
    this.billed++;
    this.booked += mine.length - before;
    this.total += amount;
    return `${level} billed ${seq} sessions ${mine.map(([id]) => id).join(" ")}`;
  }
}

function main() {
  const cfg = {};
  for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
    const f = line.trim().split(/\s+/);
    if (f[0] !== "") cfg[f[0]] = f.slice(1);
  }
  const camp = new Camp(cfg);
  const failed = camp.setup();
  if (failed !== null) {
    process.stdout.write(failed + "\n");
    return;
  }
  const out = camp.attendees.map((a) => `${a.handle}: ${camp.athlete(a)}`);
  out.push(`camp ${camp.camp} billed ${camp.billed} sessions ${camp.booked} total ${camp.total}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
