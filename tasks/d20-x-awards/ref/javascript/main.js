"use strict";
const docweave = require("./docweave");
const liftlog = require("./liftlog");
const parcelpost = require("./parcelpost");

const PAGE = 50;
const BATCH = 50;
const TRIES = 3;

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

function kindOf(e, lib) {
  if (!(e instanceof lib.LibError)) throw e;
  return e.code;
}

// Ends a medal's shipping with the reason it was given up.
class Unshipped extends Error {
  constructor(why) {
    super(why);
    this.why = why;
  }
}

class Awards {
  constructor(cfg, addresses) {
    this.site = liftlog.connect();
    this.docs = docweave.connect();
    this.post = parcelpost.connect();
    this.cfg = cfg;
    this.addresses = addresses;
    this.lift = cfg.lift[0];
    this.since = Number(cfg.since[0]);
    this.prefix = cfg.prefix[0];
    [this.account, this.origin, this.carrier, this.service] = cfg.post;
    this.medal = cfg.medal.map(Number);
    this.budget = Number(cfg.budget[0]);
    this.winners = Number(cfg.winners[0]);
    this.shipped = 0;
    this.postage = 0;
    this.noted = 0;
  }

  // Logs in and finds the club, the lift and the contenders; the line to
  // print when one of them fails, else null.
  setup() {
    const [handle, password] = this.cfg.coach;
    try {
      this.s = new Session(this.site, handle, password);
    } catch (e) {
      return `coach: ${kindOf(e, liftlog)}`;
    }
    const { s, site } = this;
    this.me = s.call((token) => site.@@ll_whoami(«token»));
    let club;
    try {
      club = s.call((token) => site.@@ll_club_find(«token, this.cfg.club[0]»));
    } catch (e) {
      return `club: ${kindOf(e, liftlog)}`;
    }
    try {
      this.exercise = s.call((token) => site.@@ll_exercise_find(«token, this.lift»)).id;
    } catch (e) {
      return `lift: ${kindOf(e, liftlog)}`;
    }
    const members = s.every((token, cursor) => site.@@ll_club_members(«token, club.id, cursor, PAGE»));
    const ids = members.map((m) => m.athlete).filter((id) => id !== this.me);
    this.contenders = [];
    for (let i = 0; i < ids.length; i += BATCH) {
      const chunk = ids.slice(i, i + BATCH);
      this.contenders.push(...s.call((token) => site.@@ll_athletes_get_many(«token, chunk»)));
    }
    return null;
  }

  // The ranked contenders as [athlete, record] pairs, best first, and how many were hidden.
  ranking() {
    const site = this.site;
    const ranked = [];
    let hidden = 0;
    for (const a of this.contenders) {
      let records;
      try {
        records = this.s.every((token, cursor) => site.@@ll_records_since(«token, a.id, this.since, cursor, PAGE»));
      } catch (e) {
        if (kindOf(e, liftlog) !== "denied") throw e;
        hidden++;
        continue;
      }
      for (const r of records) if (r.exercise === this.exercise) ranked.push([a, r]);
    }
    ranked.sort(([a, x], [b, y]) => y.grams - x.grams || x.day - y.day || a.id - b.id);
    return [ranked, hidden];
  }

  // Builds and commits the certificate; throws the failure that ends it.
  certificate(doc, handle, place, grams) {
    for (let build = 1; ; build++) {
      const b = this.docs.@@dw_begin(«doc»);
      try {
        b.@@dw_attr(«"who", handle»);
        b.@@dw_attr(«"place", String(place)»);
        b.@@dw_attr(«"grams", String(grams)»);
        b.@@dw_open_section(«`Place ${place}`»);
        b.@@dw_para(«`${handle} lifted ${grams} g`»);
        b.@@dw_close_section();
      } catch (e) {
        b.@@dw_abandon();
        if (e instanceof docweave.Broken && build < TRIES) continue;
        throw e;
      }
      for (let attempt = 1; ; attempt++) {
        try {
          b.@@dw_commit();
          return;
        } catch (e) {
          if (!(e instanceof docweave.Busy)) throw e;
          if (attempt === TRIES) {
            b.@@dw_abandon();
            throw e;
          }
        }
      }
    }
  }

  // Quotes and buys the parcel's label; returns it with its price.
  buy(parcel) {
    const post = this.post;
    let quote = post.@@pp_get_quote(«parcel, this.carrier, this.service»);
    const price = post.@@pp_quote_price(«quote»);
    if (price > this.budget) throw new Unshipped("dear");
    let failed = 0;
    for (;;) {
      try {
        return [post.@@pp_buy_label(«quote»), price];
      } catch (e) {
        if (e instanceof parcelpost.Retryable) {
          if (++failed === TRIES) throw e;
        } else if (e instanceof parcelpost.Expired) {
          quote = post.@@pp_get_quote(«parcel, this.carrier, this.service»);
        } else {
          throw e;
        }
      }
    }
  }

  tracking(label) {
    return this.post.@@pp_label_tracking(«label»);
  }

  journal(doc, root, key, value) {
    this.docs.@@dw_set_attr(«doc, root, key, value»);
  }

  // The medal's part of the winner's line.
  ship(doc, root, journal, handle) {
    const post = this.post;
    if (journal.has("label")) return `sent ${this.tracking("L" + journal.get("label"))}`;
    const to = this.addresses.get(handle);
    if (to === undefined) return "noaddress";
    let parcel = null;
    if (journal.has("parcel")) {
      parcel = "P" + journal.get("parcel");
      let status;
      try {
        status = post.@@pp_parcel_status(«parcel»);
      } catch (e) {
        if (!(e instanceof parcelpost.NotFound)) throw e;
        status = "cancelled";
      }
      if (status === "cancelled") {
        parcel = null;
      } else if (status !== "created") {
        // The label was bought, but the run stopped before journaling it.
        const label = post.@@pp_parcel_label(«parcel»);
        this.journal(doc, root, "label", label.slice(1));
        this.shipped++;
        return `shipped ${this.tracking(label)}`;
      }
    }
    if (parcel === null) {
      const [weight, length, width, height] = this.medal;
      try {
        parcel = post.@@pp_create_parcel(«this.account, weight, length, width, height»);
      } catch (e) {
        return `unshipped ${kindOf(e, parcelpost)}`;
      }
      this.journal(doc, root, "parcel", parcel.slice(1));
    }
    let label, price;
    try {
      post.@@pp_set_route(«parcel, this.origin, to»);
      [label, price] = this.buy(parcel);
    } catch (e) {
      const why = e instanceof Unshipped ? e.why : kindOf(e, parcelpost);
      post.@@pp_cancel_parcel(«parcel»);
      this.docs.@@dw_del_attr(«doc, root, "parcel"»);
      return `unshipped ${why}`;
    }
    this.journal(doc, root, "label", label.slice(1));
    this.shipped++;
    this.postage += price;
    return `shipped ${this.tracking(label)}`;
  }

  // The id of a comment of yours with the text on the record, or null.
  posted(record, text) {
    const site = this.site;
    const comments = this.s.every((token, cursor) => site.@@ll_comments_list(«token, "record", record, cursor, PAGE»));
    const c = comments.find((x) => x.author === this.me && x.text === text);
    return c === undefined ? null : c.id;
  }

  // The comment's part of the winner's line.
  comment(doc, root, journal, record, text) {
    const site = this.site;
    if (journal.has("comment")) return `comment ${journal.get("comment")}`;
    let id;
    try {
      id = this.posted(record, text);
      let posts = 0;
      while (id === null) {
        try {
          id = this.s.call((token) => site.@@ll_comment_post(«token, "record", record, text»));
        } catch (e) {
          if (!(e instanceof liftlog.Retryable)) throw e;
          posts++;
          // A lost answer may hide a comment that was posted after all.
          id = this.posted(record, text);
          if (id === null && posts === TRIES) throw e;
        }
      }
    } catch (e) {
      return `uncommented ${kindOf(e, liftlog)}`;
    }
    this.journal(doc, root, "comment", String(id));
    this.noted++;
    return `comment ${id}`;
  }

  winner(place, a, record) {
    const docs = this.docs;
    const doc = `${this.prefix}${a.id}`;
    const head = `${a.handle}: place ${place} ${record.grams} g doc ${doc}`;
    let made;
    try {
      if (docs.@@dw_exists(«doc»)) {
        made = "kept";
      } else {
        this.certificate(doc, a.handle, place, record.grams);
        made = "made";
      }
    } catch (e) {
      return `${head} ${kindOf(e, docweave)}`;
    }
    const root = docs.@@dw_root(«doc»);
    const journal = new Map(docs.@@dw_attrs(«doc, root»));
    if (journal.get("who") !== a.handle) return `${head} taken`;
    const ship = this.ship(doc, root, journal, a.handle);
    const text = `Place ${place} in ${this.lift}: ${record.grams} g`;
    const note = this.comment(doc, root, journal, record.id, text);
    return `${head} ${made} ${ship} ${note}`;
  }

  run() {
    const failed = this.setup();
    if (failed !== null) return [failed];
    const [ranked, hidden] = this.ranking();
    const out = [`ranked ${ranked.length} hidden ${hidden}`];
    const winners = ranked.slice(0, this.winners);
    winners.forEach(([a, record], i) => out.push(this.winner(i + 1, a, record)));
    let balance;
    try {
      balance = this.post.@@pp_balance(«this.account»);
    } catch (e) {
      balance = kindOf(e, parcelpost);
    }
    out.push(`awarded ${winners.length} shipped ${this.shipped} postage ${this.postage} noted ${this.noted} ` +
      `balance ${balance}`);
    return out;
  }
}

function main() {
  const cfg = {};
  const addresses = new Map();
  for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
    const f = line.trim().split(/\s+/);
    if (f[0] === "address") {
      if (!addresses.has(f[1])) addresses.set(f[1], f[2]);
    } else if (f[0] !== "") {
      cfg[f[0]] = f.slice(1);
    }
  }
  process.stdout.write(new Awards(cfg, addresses).run().map((x) => x + "\n").join(""));
}

main();
