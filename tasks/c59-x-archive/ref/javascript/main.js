"use strict";
const kvtape = require("./kvtape");
const pulse = require("./pulse");

const UPTO = "upto";
const PAGE = 100;

const eventKey = (id) => `e:${String(id).padStart(10, "0")}`;

function retried(fn) {
  for (;;) {
    try {
      return fn();
    } catch (e) {
      if (!(e instanceof pulse.Retryable)) throw e;
    }
  }
}

class Archiver {
  constructor(batchSize) {
    this.events = pulse.connect();
    this.tapes = kvtape.connect();
    this.batchSize = batchSize;
  }

  // Removes the event puts after the watermark; returns how many.
  dropTail(tape, watermark) {
    let tail = 0;
    let after = eventKey(watermark);
    for (;;) {
      const got = this.tapes.@@scan(«tape, "e:", after, PAGE»);
      tail += got.length;
      if (got.length < PAGE) break;
      after = got[got.length - 1][0];
    }
    if (tail > 0) {
      const end = this.tapes.@@records(«tape») - tail;
      this.tapes.@@rewind(«tape, end»);
    }
    return tail;
  }

  pendingEvents(sub) {
    const items = [];
    let after = 0;
    for (;;) {
      const got = this.events.@@pu_pending(«sub, after, PAGE»);
      items.push(...got);
      if (got.length < PAGE) return items;
      after = got[got.length - 1].id;
    }
  }

  // The text after "SUB: " and how many events were written.
  drain(sub, tape) {
    const { events, tapes } = this;
    try {
      events.@@pu_attach(«sub, () => true»);
      try {
        tapes.@@open(«tape»);
      } catch (e) {
        if (!(e instanceof kvtape.NotFound)) throw e;
        tapes.@@create(«tape»);
      }
    } catch (e) {
      if (!(e instanceof pulse.LibError) && !(e instanceof kvtape.LibError)) throw e;
      return [e.code, 0];
    }
    if (events.@@pu_dead_letters(«sub, 0, 1»).length > 0) retried(() => events.@@pu_redrive(«sub»));
    let watermark = 0;
    try {
      watermark = tapes.@@get(«tape, UPTO»);
    } catch (e) {
      if (!(e instanceof kvtape.NotFound)) throw e;
    }
    const dropped = this.dropTail(tape, watermark);
    const pending = this.pendingEvents(sub);
    let acked = 0;
    if (pending.some((e) => e.id <= watermark)) acked += events.@@pu_ack(«sub, watermark»);
    const fresh = pending.filter((e) => e.id > watermark);
    for (let i = 0; i < fresh.length; i += this.batchSize) {
      const batch = fresh.slice(i, i + this.batchSize);
      for (const e of batch) tapes.@@put(«tape, eventKey(e.id), e.value»);
      watermark = batch[batch.length - 1].id;
      tapes.@@put(«tape, UPTO, watermark»);
      acked += events.@@pu_ack(«sub, watermark»);
    }
    return [`dropped ${dropped} wrote ${fresh.length} acked ${acked} at ${watermark}`, fresh.length];
  }
}

function main() {
  const lines = require("fs")
    .readFileSync(0, "utf8")
    .split("\n")
    .map((l) => l.trim().split(/\s+/))
    .filter((f) => f[0] !== "");
  const a = new Archiver(Number(lines[0][1]));
  const source = lines[1][1];
  const out = [];
  let total = 0;
  for (const [, sub, tape] of lines.slice(2)) {
    const [text, wrote] = a.drain(Number(sub), tape);
    out.push(`${sub}: ${text}`);
    total += wrote;
    if (wrote === 0) continue;
    try {
      out.push(`notified ${retried(() => a.events.@@pu_publish(«source, wrote»))}`);
    } catch (e) {
      if (!(e instanceof pulse.LibError)) throw e;
      out.push(`notify ${e.code}`);
    }
  }
  out.push(`archived ${total}`);
  process.stdout.write(out.map((x) => x + "\n").join(""));
}

main();
