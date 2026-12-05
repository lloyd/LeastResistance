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
}

const words = (text) => new Set((text.match(/[A-Za-z]+/g) || []).map((w) => w.toLowerCase()));
const byString = (a, b) => (a < b ? -1 : a > b ? 1 : 0);

class Moderator {
  constructor(client, s) {
    this.client = client;
    this.s = s;
    this.me = s.call((token) => client.@@ll_whoami(«token»));
  }

  // Posts a club comment exactly once; count is how many the club had before.
  post(club, text, count) {
    const { client, s } = this;
    for (;;) {
      try {
        s.call((token) => client.@@ll_comment_post(«token, "club", club, text»));
        return;
      } catch (e) {
        if (!(e instanceof liftlog.Retryable)) throw e;
        // A lost answer still left the comment behind.
        if (s.call((token) => client.@@ll_comments_count(«token, "club", club»)) > count) return;
      }
    }
  }

  comments(club) {
    const { client, s } = this;
    const items = [];
    let cursor = "";
    do {
      let page;
      [page, cursor] = s.call((token) => client.@@ll_comments_list(«token, "club", club, cursor, 50»));
      items.push(...page);
    } while (cursor !== "");
    return items;
  }

  moderate(name, banned) {
    const { client, s, me } = this;
    let club;
    try {
      club = s.call((token) => client.@@ll_club_find(«token, name»)).id;
    } catch (e) {
      if (e instanceof liftlog.NotFound || e instanceof liftlog.Invalid) return [`${name}: no such club`];
      throw e;
    }
    let role = "";
    try {
      role = s.call((token) => client.@@ll_club_role(«token, club, me»));
    } catch (e) {
      if (!(e instanceof liftlog.NotFound)) throw e;
    }
    if (role !== "owner" && role !== "admin") return [`${name}: not a moderator`];
    const comments = this.comments(club);
    const bad = comments.filter((k) => [...words(k.text)].some((w) => banned.has(w)));
    const authors = [...new Set(bad.map((k) => k.author))].sort((a, b) => a - b);
    const handles = new Map();
    for (let i = 0; i < authors.length; i += 50) {
      const ids = authors.slice(i, i + 50);
      for (const a of s.call((token) => client.@@ll_athletes_get_many(«token, ids»))) handles.set(a.id, a.handle);
    }
    const out = [];
    const strikes = new Map();
    for (const k of bad) {
      s.call((token) => client.@@ll_comment_delete(«token, k.id»));
      out.push(`removed ${k.id} by ${handles.get(k.author)}`);
      if (k.author !== me) strikes.set(k.author, (strikes.get(k.author) || 0) + 1);
    }
    let count = comments.length - bad.length;
    let warned = 0;
    let kicked = 0;
    for (const a of [...strikes.keys()].sort((x, y) => byString(handles.get(x), handles.get(y)))) {
      const h = handles.get(a);
      if (strikes.get(a) === 1) {
        this.post(club, `@${h} please keep it civil`, count);
        count++;
        warned++;
        out.push(`warned ${h}`);
        continue;
      }
      try {
        s.call((token) => client.@@ll_club_kick(«token, club, a»));
        kicked++;
        out.push(`kicked ${h}`);
      } catch (e) {
        if (e instanceof liftlog.Denied) out.push(`${h}: may not kick`);
        else if (e instanceof liftlog.NotFound) out.push(`${h}: already gone`);
        else throw e;
      }
    }
    if (bad.length > 0) this.post(club, `Moderated: ${bad.length} removed`, count);
    out.push(`${name}: ${bad.length} removed, ${warned} warned, ${kicked} kicked`);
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
  const mod = new Moderator(client, s);
  for (const line of lines.slice(1)) {
    const f = line.trim().split(/\s+/);
    if (f[0] === "moderate") out.push(...mod.moderate(f[1], new Set(f.slice(2))));
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
