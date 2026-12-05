"use strict";
const ledger = require("./ledger");

const TRIES = 3;

// The text after "ID: " and which count it adds to.
function sync(c, fid, day, debit, credit, amount, memo) {
  const key = `feed:${fid}`;
  try {
    return [`seen ${c.@@lg_entry_by_key(«key»)}`, "seen"];
  } catch (e) {
    if (e.code !== "not_found") throw e;
  }
  const draft = c.@@lg_new_draft(«memo»);
  try {
    c.@@lg_draft_add(«draft, debit, amount»);
    c.@@lg_draft_add(«draft, credit, -amount»);
    const date = Number(day.replace(/-/g, ""));
    for (let tries = 1; tries <= TRIES; tries++) {
      try {
        return [`posted ${c.@@lg_post(«draft, key, date»)} tries ${tries}`, "posted"];
      } catch (e) {
        if (e.code !== "retryable") throw e;
      }
    }
  } catch (e) {
    c.@@lg_draft_discard(«draft»);
    throw e;
  }
  // A retryable failure may hide a commit, and only the key can tell.
  try {
    return [`posted ${c.@@lg_entry_by_key(«key»)} tries ${TRIES}`, "posted"];
  } catch (e) {
    if (e.code !== "not_found") throw e;
  }
  c.@@lg_draft_discard(«draft»);
  return ["gave up", "failed"];
}

function main() {
  const c = ledger.connect();
  const out = [];
  const counts = { posted: 0, seen: 0, failed: 0 };
  const input = require("fs").readFileSync(0, "utf8");
  for (const line of input.split("\n")) {
    const f = line.trim().split(/\s+/);
    if (f.length < 6) continue;
    const [fid, day, debit, credit, amount, memo] = f;
    let msg;
    let what;
    try {
      [msg, what] = sync(c, fid, day, debit, credit, Number(amount), memo);
    } catch (e) {
      if (!e.code) throw e;
      [msg, what] = [e.code, "failed"];
    }
    out.push(`${fid}: ${msg}`);
    counts[what]++;
  }
  out.push(`posted ${counts.posted} seen ${counts.seen} failed ${counts.failed}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
