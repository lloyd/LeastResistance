"use strict";
const liftlog = require("./liftlog");

// Makes calls with a token, riding out the rate limit, expired tokens and
// retryable trouble, which on this site never takes effect.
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
        } else if (!(e instanceof liftlog.Retryable)) {
          throw e;
        }
      }
    }
  }
}

function parse(lines) {
  const workouts = [];
  for (const line of lines) {
    const f = line.trim().split(/\s+/);
    if (f[0] === "workout") workouts.push({ key: f[1], day: Number(f[2]), title: f[3], sets: [] });
    else if (f[0] === "set" && workouts.length > 0) {
      workouts[workouts.length - 1].sets.push({ name: f[1], grams: Number(f[2]), reps: Number(f[3]) });
    }
  }
  return workouts;
}

// Runs fn and returns the kind of library error it threw, or null.
function failure(fn, ...kinds) {
  try {
    fn();
    return null;
  } catch (e) {
    for (const k of kinds) if (e instanceof k) return k;
    throw e;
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
}
if (s === null) {
  out.push("login denied");
} else {
  const me = s.call((token) => client.@@ll_whoami(«token»));
  const exercises = new Map();
  const exerciseId = (name) => {
    if (!exercises.has(name)) {
      let id = null;
      failure(() => {
        id = s.call((token) => client.@@ll_exercise_find(«token, name»)).id;
      }, liftlog.NotFound, liftlog.Invalid);
      exercises.set(name, id);
    }
    return exercises.get(name);
  };
  let imported = 0;
  for (const { key, day, title, sets } of parse(lines.slice(1))) {
    let found = null;
    const err = failure(() => {
      found = s.call((token) => client.@@ll_workout_find(«token, me, key»));
    }, liftlog.NotFound, liftlog.Invalid);
    if (err === liftlog.Invalid) {
      out.push(`${key}: invalid`);
      continue;
    }
    if (found !== null) {
      out.push(`${key}: exists as ${found.id}`);
      continue;
    }
    if (sets.length === 0) {
      out.push(`${key}: empty`);
      continue;
    }
    const unknown = sets.find((x) => exerciseId(x.name) === null);
    if (unknown !== undefined) {
      out.push(`${key}: unknown exercise ${unknown.name}`);
      continue;
    }
    let upload = 0;
    if (failure(() => {
      upload = s.call((token) => client.@@ll_upload_begin(«token, day, title, key»));
    }, liftlog.Invalid)) {
      out.push(`${key}: invalid`);
      continue;
    }
    const bad = failure(() => {
      for (const x of sets) {
        const ex = exercises.get(x.name);
        s.call((token) => client.@@ll_upload_add(«token, upload, ex, x.grams, x.reps»));
      }
    }, liftlog.Invalid);
    if (bad) {
      s.call((token) => client.@@ll_upload_abort(«token, upload»));
      out.push(`${key}: invalid`);
      continue;
    }
    const workout = s.call((token) => client.@@ll_upload_commit(«token, upload»));
    out.push(`${key}: imported as ${workout}`);
    imported++;
  }
  out.push(`imported ${imported}`);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
