"use strict";
const ledger = require("./ledger");
const liftlog = require("./liftlog");

const TAG = "booked";
const POOL = "pool";
const TRIES = 3;
const BATCH = 20;
const PAGE = 50;

// Makes liftlog calls with a token, riding out the rate limit and expired tokens.
class Session {
  constructor(client, handle, password) {
    this.client = client;
    this.handle = handle;
    this.password = password;
    this.token = client.@@ll_login(«handle, password»);
  }

  call(fn) {
    for (;;) {
      try {
        return fn(this.token);
      } catch (e) {
        if (e instanceof liftlog.RateLimited) {
          const ticks = this.call((token) => this.client.@@ll_retry_after(«token»));
          if (ticks > 0) this.call((token) => this.client.@@ll_wait(«token, ticks»));
        } else if (e instanceof liftlog.Expired) {
          this.token = this.client.@@ll_login(«this.handle, this.password»);
        } else {
          throw e;
        }
      }
    }
  }

  // Every item of a paged list; page(token, cursor) reads one page.
  every(page) {
    const items = [];
    let cursor = "";
    do {
      const [got, next] = this.call((token) => page(token, cursor));
      items.push(...got);
      cursor = next;
    } while (cursor !== "");
    return items;
  }
}

// The entry's sequence number and the posts made, or null if none committed.
function post(books, draft, key, date) {
  for (let tries = 1; tries <= TRIES; tries++) {
    try {
      return [books.@@lg_post(«draft, key, date»), tries];
    } catch (e) {
      if (e.code !== "retryable") throw e;
    }
  }
  // A retryable failure may hide a commit, and only the key can tell.
  try {
    return [books.@@lg_entry_by_key(«key»), TRIES];
  } catch (e) {
    if (e.code !== "not_found") throw e;
  }
  return null;
}

class Sync {
  constructor(site, books, date) {
    this.site = site;
    this.books = books;
    this.date = date;
    this.posted = 0;
    this.found = 0;
    this.total = 0;
  }

  postLoad(s, account, w, load) {
    const books = this.books;
    const key = `train:${s.handle}:${w.key}`;
    const draft = books.@@lg_new_draft(«`w${w.id}`»);
    let done;
    try {
      books.@@lg_draft_add(«draft, account, load»);
      books.@@lg_draft_add(«draft, POOL, -load»);
      done = post(books, draft, key, this.date);
    } catch (e) {
      if (!(e instanceof ledger.LibError)) throw e;
      books.@@lg_draft_discard(«draft»);
      return e.code;
    }
    if (done === null) {
      books.@@lg_draft_discard(«draft»);
      return "gave up";
    }
    s.call((token) => this.site.@@ll_workout_tag(«token, w.id, TAG»));
    this.posted++;
    this.total += load;
    return `posted ${done[0]} tries ${done[1]}`;
  }

  athlete(handle, password, first, last, out) {
    const { site, books } = this;
    let s;
    try {
      s = new Session(site, handle, password);
    } catch (e) {
      if (!(e instanceof liftlog.Denied)) throw e;
      out.push(`${handle}: login denied`);
      return;
    }
    const account = `load:${handle}`;
    try {
      if (!books.@@lg_account_exists(«account»)) {
        books.@@lg_open_account(«account, "expense", "KGR"»);
        out.push(`${handle}: opened ${account}`);
      }
    } catch (e) {
      if (!(e instanceof ledger.LibError)) throw e;
      out.push(`${handle}: ${e.code}`);
      return;
    }
    const me = s.call((token) => site.@@ll_whoami(«token»));
    let workouts;
    try {
      workouts = s.every((token, cursor) => site.@@ll_workouts_list(«token, me, first, last, cursor, PAGE»));
    } catch (e) {
      if (!(e instanceof liftlog.Invalid)) throw e;
      out.push(`${handle}: invalid`);
      return;
    }
    workouts = workouts.filter((w) => w.key !== "");
    if (workouts.length === 0) return;
    const booked = new Set(
      s.every((token, cursor) => site.@@ll_workouts_tagged(«token, me, TAG, cursor, PAGE»)).map((w) => w.id),
    );
    const result = new Map();
    const todo = [];
    for (const w of workouts) {
      if (booked.has(w.id)) {
        result.set(w.id, "booked");
        continue;
      }
      let seq;
      try {
        seq = books.@@lg_entry_by_key(«`train:${handle}:${w.key}`»);
      } catch (e) {
        if (e instanceof ledger.Invalid) result.set(w.id, "invalid");
        else if (e instanceof ledger.NotFound) todo.push(w);
        else throw e;
        continue;
      }
      s.call((token) => site.@@ll_workout_tag(«token, w.id, TAG»));
      result.set(w.id, `found ${seq}`);
      this.found++;
    }
    const volume = new Map(todo.map((w) => [w.id, 0]));
    const ids = todo.filter((w) => w.sets > 0).map((w) => w.id);
    for (let i = 0; i < ids.length; i += BATCH) {
      const chunk = ids.slice(i, i + BATCH);
      for (const st of s.call((token) => site.@@ll_sets_for_workouts(«token, chunk»))) {
        volume.set(st.workout, volume.get(st.workout) + st.grams * st.reps);
      }
    }
    for (const w of todo) {
      const load = Math.floor(volume.get(w.id) / 1000);
      result.set(w.id, load > 0 ? this.postLoad(s, account, w, load) : "no load");
    }
    for (const w of workouts) out.push(`${handle} ${w.key}: ${result.get(w.id)}`);
  }
}

function main() {
  const lines = require("fs")
    .readFileSync(0, "utf8")
    .split("\n")
    .map((l) => l.trim().split(/\s+/))
    .filter((f) => f[0] !== "");
  const sync = new Sync(liftlog.connect(), ledger.connect(), Number(lines[0][1]));
  const out = [];
  for (const [, handle, password, first, last] of lines.slice(1)) {
    sync.athlete(handle, password, Number(first), Number(last), out);
  }
  out.push(`posted ${sync.posted} found ${sync.found} load ${sync.total}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
