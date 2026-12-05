"use strict";
const liftlog = require("./liftlog");

// Makes calls with a token, riding out the rate limit and expired tokens.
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

  pages(fetch) {
    const items = [];
    let cursor = "";
    do {
      let page;
      [page, cursor] = this.call((token) => fetch(token, cursor));
      items.push(...page);
    } while (cursor !== "");
    return items;
  }
}

class Thanker {
  constructor(client, s) {
    this.client = client;
    this.s = s;
    this.me = s.call((token) => client.@@ll_whoami(«token»));
  }

  comments(workout) {
    return this.s.pages((token, cursor) => this.client.@@ll_comments_list(«token, "workout", workout, cursor, 50»));
  }

  // Posts a reply exactly once and returns its id.
  reply(workout, text) {
    for (;;) {
      try {
        return this.s.call((token) => this.client.@@ll_comment_post(«token, "workout", workout, text»));
      } catch (e) {
        if (!(e instanceof liftlog.Retryable)) throw e;
        // A lost answer still left the reply behind.
        const found = this.comments(workout).find((k) => k.author === this.me && k.text === text);
        if (found !== undefined) return found.id;
      }
    }
  }

  thank(first, last) {
    const { client, s, me } = this;
    const head = `thank ${first} ${last}`;
    let workouts;
    try {
      workouts = s.pages((token, cursor) => client.@@ll_workouts_list(«token, me, first, last, cursor, 50»));
    } catch (e) {
      if (e instanceof liftlog.Invalid) return [`${head}: bad range`];
      throw e;
    }
    const threads = workouts.map((w) => [w.id, this.comments(w.id)]);
    const authors = [...new Set(threads.flatMap(([, ks]) => ks.map((k) => k.author)).filter((a) => a !== me))];
    authors.sort((a, b) => a - b);
    const handles = new Map();
    for (let i = 0; i < authors.length; i += 50) {
      const ids = authors.slice(i, i + 50);
      for (const a of s.call((token) => client.@@ll_athletes_get_many(«token, ids»))) handles.set(a.id, a.handle);
    }
    const out = [];
    let replied = 0;
    let removed = 0;
    for (const [workout, ks] of threads) {
      const want = new Map();
      for (const k of ks) if (k.author !== me) want.set(`thanks @${handles.get(k.author)} re #${k.id}`, k.id);
      const kept = new Set();
      for (const k of ks) {
        if (k.author !== me || !k.text.startsWith("thanks @")) continue;
        if (want.has(k.text) && !kept.has(k.text)) {
          kept.add(k.text);
          continue;
        }
        s.call((token) => client.@@ll_comment_delete(«token, k.id»));
        removed++;
        out.push(`removed ${k.id}`);
      }
      for (const [text, target] of want) {
        if (kept.has(text)) continue;
        out.push(`reply ${this.reply(workout, text)} to ${target}`);
        replied++;
      }
    }
    out.push(`${head}: ${replied} replied, ${removed} removed`);
    return out;
  }
}

const lines = require("fs").readFileSync(0, "utf8").split("\n").filter((l) => l.trim() !== "");
const [, handle, password] = lines[0].trim().split(/\s+/);
const client = liftlog.connect();
const out = [];
let s = null;
try {
  s = new Session(client, handle, password);
} catch (e) {
  if (!(e instanceof liftlog.Denied)) throw e;
  out.push("login denied");
}
if (s !== null) {
  const th = new Thanker(client, s);
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    if (f.length === 3 && f[0] === "thank") out.push(...th.thank(Number(f[1]), Number(f[2])));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
