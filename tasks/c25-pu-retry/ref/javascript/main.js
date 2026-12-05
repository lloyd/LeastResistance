"use strict";
const pulse = require("./pulse");

const TRIES = 3;
const client = pulse.connect();
const out = [];

function handlerFor(id) {
  return (ev) => {
    const ok = ev.value >= 0;
    out.push(`got ${id()} ${ev.id} ${ev.value} ${ok ? "ok" : "fail"}`);
    return ok;
  };
}

function retried(fn) {
  for (let k = 1; ; k++) {
    try {
      return [fn(), k];
    } catch (e) {
      if (!(e instanceof pulse.Retryable) || k === TRIES) throw e;
    }
  }
}

for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f[0] === "") continue;
  const [op, ...a] = f;
  try {
    switch (op) {
      case "watch": {
        let sub = 0;
        const handler = handlerFor(() => sub);
        sub = client.@@pu_subscribe(«a[0], handler»);
        out.push(`watching ${a[0]} as ${sub}`);
        break;
      }
      case "attach": {
        const sub = Number(a[0]);
        const handler = handlerFor(() => sub);
        out.push(`attached ${sub} handled ${client.@@pu_attach(«sub, handler»)}`);
        break;
      }
      case "detach":
        client.@@pu_detach(«Number(a[0])»);
        out.push(`detached ${a[0]}`);
        break;
      case "status": {
        const sub = Number(a[0]);
        const target = client.@@pu_target(«sub»);
        out.push(`${sub} on ${target} ${client.@@pu_attached(«sub») ? "attached" : "detached"}`);
        break;
      }
      case "publish": {
        const [id, k] = retried(() => client.@@pu_publish(«a[0], Number(a[1])»));
        out.push(`published ${id} tries ${k}`);
        break;
      }
      case "at":
        client.@@pu_schedule(«a[0], Number(a[1]), Number(a[2])»);
        out.push("scheduled");
        break;
      case "cancel":
        out.push(`cancelled ${client.@@pu_cancel_scheduled(«a[0], Number(a[1])»)}`);
        break;
      case "run":
        out.push(`emitted ${client.@@pu_advance(«Number(a[0])»)}`);
        break;
      case "next":
        try {
          out.push(`next ${client.@@pu_next_due()}`);
        } catch (e) {
          if (!(e instanceof pulse.NotFound)) throw e;
          out.push("next none");
        }
        break;
      case "now":
        out.push(`now ${client.@@pu_now()}`);
        break;
      case "redrive": {
        const sub = Number(a[0]);
        const [moved, k] = retried(() => client.@@pu_redrive(«sub»));
        out.push(`redriven ${sub} moved ${moved} tries ${k}`);
        break;
      }
      case "nack":
        client.@@pu_nack(«Number(a[0]), Number(a[1])»);
        out.push("nacked");
        break;
      case "ack":
        out.push(`acked ${client.@@pu_ack(«Number(a[0]), Number.MAX_SAFE_INTEGER»)}`);
        break;
    }
  } catch (e) {
    if (e instanceof pulse.Retryable) out.push(`gave up after ${TRIES} tries`);
    else if (e instanceof pulse.LibError) out.push(`error ${e.code}`);
    else throw e;
  }
}
process.stdout.write(out.map((x) => x + "\n").join(""));
