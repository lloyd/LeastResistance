"use strict";
const fs = require("fs");
const docweave = require("./docweave");
const kvtape = require("./kvtape");
const pulse = require("./pulse");

const PAGE = 100;
const TRIES = 3;
const NEXT = "next";

function windowPrefix(end) {
  return `w:${String(end).padStart(12, "0")}:`;
}

function sum(evs) {
  return evs.reduce((s, e) => s + e.value, 0);
}

function parse(text) {
  const cfg = { watches: [] };
  for (const line of text.split("\n")) {
    const f = line.split(/\s+/).filter((x) => x);
    if (f.length === 0) continue;
    if (f[0] === "tape") cfg.tape = f[1];
    else if (f[0] === "reports") cfg.prefix = f[1];
    else if (f[0] === "index") cfg.index = f[1];
    else if (f[0] === "window") [cfg.size, cfg.first, cfg.until] = f.slice(1, 4).map(Number);
    else if (f[0] === "notify") cfg.source = f[1];
    else if (f[0] === "follow") {
      const label = line.split(" ").slice(3).join(" ");
      cfg.watches.push({ sub: Number(f[1]), floor: Number(f[2]), label, rejected: 0 });
    }
  }
  return cfg;
}

// Builds a document with a fresh builder from start(), running body on it,
// and commits; throws the failure that ends the attempt.
function weave(start, body) {
  for (let build = 1; ; build++) {
    const b = start();
    try {
      body(b);
    } catch (e) {
      b.@@dw_abandon();
      if (e instanceof docweave.Broken && build < TRIES) continue;
      throw e;
    }
    for (let attempt = 1; ; attempt++) {
      try {
        return b.@@dw_commit();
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

class Digest {
  constructor(cfg) {
    this.cfg = cfg;
    this.events = pulse.connect();
    this.docs = docweave.connect();
    this.tapes = kvtape.connect();
    this.out = [];
    this.clock = 0;
  }

  say(text) {
    this.out.push(text);
  }

  attach() {
    const attached = [];
    for (const w of this.cfg.watches) {
      const handler = (ev) => {
        if (ev.value >= w.floor) return true;
        w.rejected++;
        return false;
      };
      let handled;
      try {
        handled = this.events.@@pu_attach(«w.sub, handler»);
      } catch (e) {
        if (!(e instanceof pulse.LibError)) throw e;
        this.say(`${w.sub}: ${e.code}`);
        continue;
      }
      let text = `${w.sub}: attached ${handled}`;
      if (this.events.@@pu_dead_letters(«w.sub, 0, 1»).length > 0) text += " " + this.redrive(w.sub);
      this.say(text);
      attached.push(w);
    }
    return attached;
  }

  redrive(sub) {
    for (let i = 0; i < TRIES; i++) {
      try {
        return `redrove ${this.events.@@pu_redrive(«sub»)}`;
      } catch (e) {
        if (!(e instanceof pulse.Retryable)) throw e;
      }
    }
    return "stalled";
  }

  // The pending events up to tick end, reading no further than needed.
  due(sub, end) {
    const got = [];
    let after = 0;
    for (;;) {
      const page = this.events.@@pu_pending(«sub, after, PAGE»);
      for (const e of page) if (e.tick <= end) got.push(e);
      if (page.length < PAGE || page[page.length - 1].tick > end) return got;
      after = page[page.length - 1].id;
    }
  }

  render(name, start, end, report) {
    return weave(
      () => this.docs.@@dw_begin(«name»),
      (b) => {
        b.@@dw_attr(«"from", String(start)»);
        b.@@dw_attr(«"to", String(end)»);
        for (const [w, evs] of report) {
          if (evs.length === 0) continue;
          b.@@dw_open_section(«w.label»);
          b.@@dw_attr(«"sub", String(w.sub)»);
          b.@@dw_open_list(«false»);
          for (const e of evs) {
            const text = `#${e.id} at ${e.tick}: ${e.value}`;
            b.@@dw_item(«text»);
          }
          b.@@dw_close_list();
          const total = `total ${sum(evs)}`;
          b.@@dw_para(«total»);
          b.@@dw_close_section();
        }
      },
    );
  }

  record(end, report) {
    const tape = this.cfg.tape;
    const prefix = windowPrefix(end);
    const live = new Map(this.tapes.@@scan(«tape, prefix, "", PAGE»));
    const want = [[prefix + "count", report.reduce((n, [, evs]) => n + evs.length, 0)]];
    for (const [w, evs] of report) if (evs.length > 0) want.push([`${prefix}sub:${w.sub}`, sum(evs)]);
    for (const [key, value] of want) {
      if (live.get(key) !== value) this.tapes.@@put(«tape, key, value»);
    }
    this.tapes.@@put(«tape, NEXT, end»);
  }

  windows(watches, from) {
    const cfg = this.cfg;
    let start = from;
    let done = 0;
    let total = 0;
    while (start + cfg.size <= cfg.until) {
      const end = start + cfg.size;
      if (this.clock < end) {
        this.events.@@pu_advance_to(«end»);
        this.clock = end;
      }
      const due = new Map(watches.map((w) => [w.sub, this.due(w.sub, end)]));
      const report = watches.map((w) => [w, due.get(w.sub).filter((e) => e.tick > start)]);
      const name = `${cfg.prefix}${end}`;
      let made = null;
      try {
        if (!this.docs.@@dw_exists(«name»)) made = this.render(name, start, end, report);
      } catch (e) {
        if (!(e instanceof docweave.LibError)) throw e;
        this.say(`${end}: ${e.code}`);
        break;
      }
      this.record(end, report);
      let acked = 0;
      for (const w of watches) {
        const evs = due.get(w.sub);
        if (evs.length > 0) acked += this.events.@@pu_ack(«w.sub, evs[evs.length - 1].id»);
      }
      const count = report.reduce((n, [, evs]) => n + evs.length, 0);
      const how = made === null ? "kept" : `made ${made}`;
      this.say(`${end}: ${name} ${how} events ${count} acked ${acked}`);
      done++;
      total += count;
      start = end;
    }
    return [done, total];
  }

  // The root of the existing index and the END of the last window it lists.
  listedUpto(name) {
    const root = this.docs.@@dw_root(«name»);
    const kids = this.docs.@@dw_children(«name, root»);
    if (kids.length === 0) return [root, 0];
    const last = kids[kids.length - 1];
    try {
      return [root, Number(this.docs.@@dw_get_attr(«name, last, "to"»))];
    } catch (e) {
      if (!(e instanceof docweave.NotFound)) throw e;
      return [root, 0];
    }
  }

  recordedAfter(upto) {
    const found = [];
    let after = "";
    for (;;) {
      const page = this.tapes.@@scan(«this.cfg.tape, "w:", after, PAGE»);
      for (const [key, value] of page) {
        const end = Number(key.slice(2, 14));
        if (key.endsWith(":count") && end > upto) found.push([end, value]);
      }
      if (page.length < PAGE) return found;
      after = page[page.length - 1][0];
    }
  }

  index() {
    const name = this.cfg.index;
    let exists;
    try {
      exists = this.docs.@@dw_exists(«name»);
    } catch (e) {
      if (!(e instanceof docweave.LibError)) throw e;
      this.say(`index: ${e.code}`);
      return;
    }
    const [root, upto] = exists ? this.listedUpto(name) : [0, 0];
    const fresh = this.recordedAfter(upto);
    if (fresh.length === 0) {
      this.say(`index ${name} added 0`);
      return;
    }
    try {
      weave(
        () => (exists ? this.docs.@@dw_graft(«name, root, -1») : this.docs.@@dw_begin(«name»)),
        (b) => {
          for (const [end, n] of fresh) {
            const text = `${end}: ${n} events`;
            b.@@dw_open_para();
            b.@@dw_attr(«"to", String(end)»);
            b.@@dw_plain(«text»);
            b.@@dw_close_para();
          }
        },
      );
    } catch (e) {
      if (!(e instanceof docweave.LibError)) throw e;
      this.say(`index: ${e.code}`);
      return;
    }
    this.say(`index ${name} added ${fresh.length}`);
  }

  notify(count) {
    for (let i = 0; i < TRIES; i++) {
      try {
        this.say(`notified ${this.events.@@pu_publish(«this.cfg.source, count»)}`);
        return;
      } catch (e) {
        if (!(e instanceof pulse.LibError)) throw e;
        if (!(e instanceof pulse.Retryable)) {
          this.say(`notify ${e.code}`);
          return;
        }
      }
    }
    this.say("notify retryable");
  }

  run() {
    const cfg = this.cfg;
    try {
      try {
        this.tapes.@@open(«cfg.tape»);
      } catch (e) {
        if (!(e instanceof kvtape.NotFound)) throw e;
        this.tapes.@@create(«cfg.tape»);
      }
    } catch (e) {
      if (!(e instanceof kvtape.LibError)) throw e;
      this.say(`tape: ${e.code}`);
      return;
    }
    let start;
    try {
      start = this.tapes.@@get(«cfg.tape, NEXT»);
    } catch (e) {
      if (!(e instanceof kvtape.NotFound)) throw e;
      start = cfg.first;
    }
    this.say(`start ${start}`);
    this.clock = this.events.@@pu_now();
    const watches = this.attach();
    const [done, total] = this.windows(watches, start);
    this.index();
    if (total > 0) this.notify(total);
    const rejected = watches.reduce((n, w) => n + w.rejected, 0);
    this.say(`reported ${done} windows ${total} events rejected ${rejected}`);
  }
}

const d = new Digest(parse(fs.readFileSync(0, "utf8")));
d.run();
process.stdout.write(d.out.map((line) => line + "\n").join(""));
