"use strict";
const ledger = require("./ledger");

const TRIES = 3;

class Fixer {
  constructor() {
    this.c = ledger.connect();
  }

  // The call's result, retried while the store says to; after the last try
  // the key tells whether one committed. null if none did.
  retried(call, key) {
    for (let i = 0; i < TRIES; i++) {
      try {
        return call();
      } catch (e) {
        if (e.code !== "retryable") throw e;
      }
    }
    return this.lookup(key);
  }

  lookup(key) {
    try {
      return this.c.@@lg_entry_by_key(«key»);
    } catch (e) {
      if (e.code !== "not_found") throw e;
      return null;
    }
  }

  fix(seq, key, date, lines) {
    const c = this.c;
    const done = this.lookup(key);
    if (done !== null) return [`already ${done}`, "already"];
    const memo = c.@@lg_entry_memo(«seq»);
    const draft = c.@@lg_new_draft(«memo»);
    const revKey = `${key}:rev`;
    let rev;
    try {
      for (const [account, v] of lines) c.@@lg_draft_add(«draft, account, v»);
      rev = this.retried(() => c.@@lg_reverse(«seq, revKey, date»), revKey);
    } catch (e) {
      c.@@lg_draft_discard(«draft»);
      throw e;
    }
    if (rev === null) {
      c.@@lg_draft_discard(«draft»);
      return ["gave up", "failed"];
    }
    let why = "retryable";
    let made = null;
    try {
      made = this.retried(() => c.@@lg_post(«draft, key, date»), key);
    } catch (e) {
      if (!e.code) throw e;
      why = e.code;
    }
    if (made !== null) return [`reversed ${seq} as ${rev} posted ${made}`, "fixed"];
    c.@@lg_draft_discard(«draft»);
    const undoKey = `${key}:undo`;
    let undo = null;
    try {
      undo = this.retried(() => c.@@lg_reverse(«rev, undoKey, date»), undoKey);
    } catch (e) {
      if (!e.code) throw e;
    }
    return [undo !== null ? `rolled back ${why}` : `rollback failed ${why}`, "failed"];
  }
}

function main() {
  const blocks = [];
  const input = require("fs").readFileSync(0, "utf8");
  for (const line of input.split("\n")) {
    const f = line.trim().split(/\s+/);
    if (f[0] === "") continue;
    if (f[0] === "fix") blocks.push([Number(f[1]), f[2], Number(f[3].replace(/-/g, "")), []]);
    else if (f[0] !== "end") blocks[blocks.length - 1][3].push([f[0], Number(f[1])]);
  }
  const fixer = new Fixer();
  const out = [];
  const counts = { fixed: 0, failed: 0, already: 0 };
  for (const [seq, key, date, lines] of blocks) {
    let msg;
    let what;
    try {
      [msg, what] = fixer.fix(seq, key, date, lines);
    } catch (e) {
      if (!e.code) throw e;
      [msg, what] = [e.code, "failed"];
    }
    out.push(`${key}: ${msg}`);
    counts[what]++;
  }
  out.push(`fixed ${counts.fixed} failed ${counts.failed} already ${counts.already}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
