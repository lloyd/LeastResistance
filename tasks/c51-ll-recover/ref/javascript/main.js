"use strict";
const liftlog = require("./liftlog");

const ATTEMPTS = 3;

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

// The upload failed for good and must be aborted.
class Broken extends Error {}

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

class Importer {
  constructor(client, s) {
    this.client = client;
    this.s = s;
  }

  uploads() {
    const items = [];
    let cursor = "";
    do {
      let page;
      [page, cursor] = this.s.call((token) => this.client.@@ll_uploads_list(«token, cursor, 50»));
      items.push(...page);
    } while (cursor !== "");
    return items;
  }

  begin(day, title, key) {
    let lost = false;
    for (;;) {
      try {
        return this.s.call((token) => this.client.@@ll_upload_begin(«token, day, title, key»));
      } catch (e) {
        if (e instanceof liftlog.Retryable) {
          lost = true;
        } else if (e instanceof liftlog.Conflict && lost) {
          // Only an earlier attempt whose answer was lost holds the key now.
          return this.uploads().find((u) => u.key === key && u.state === "open").id;
        } else {
          throw e;
        }
      }
    }
  }

  add(upload, have, exercise, grams, reps) {
    for (;;) {
      try {
        return this.s.call((token) => this.client.@@ll_upload_add(«token, upload, exercise, grams, reps»));
      } catch (e) {
        if (e instanceof liftlog.Failed) throw new Broken();
        if (!(e instanceof liftlog.Retryable)) throw e;
        if (this.s.call((token) => this.client.@@ll_upload_get(«token, upload»)).lines === have + 1) return have + 1;
      }
    }
  }

  commit(upload) {
    let retried = false;
    for (;;) {
      try {
        return this.s.call((token) => this.client.@@ll_upload_commit(«token, upload»));
      } catch (e) {
        if (e instanceof liftlog.Failed) throw new Broken();
        if (e instanceof liftlog.Retryable) {
          retried = true;
        } else if (e instanceof liftlog.Conflict && retried) {
          return this.s.call((token) => this.client.@@ll_upload_get(«token, upload»)).workout;
        } else {
          throw e;
        }
      }
    }
  }

  abort(upload) {
    this.s.call((token) => this.client.@@ll_upload_abort(«token, upload»));
  }

  // The new workout's id, null if something is invalid, or 0 if every attempt failed.
  run(day, title, key, lines) {
    for (let attempt = 0; attempt < ATTEMPTS; attempt++) {
      let upload;
      try {
        upload = this.begin(day, title, key);
      } catch (e) {
        if (e instanceof liftlog.Invalid) return null;
        throw e;
      }
      try {
        lines.forEach(([exercise, grams, reps], i) => this.add(upload, i, exercise, grams, reps));
        return this.commit(upload);
      } catch (e) {
        if (!(e instanceof liftlog.Invalid) && !(e instanceof Broken)) throw e;
        this.abort(upload);
        if (e instanceof liftlog.Invalid) return null;
      }
    }
    return 0;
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
  const im = new Importer(client, s);
  const me = s.call((token) => client.@@ll_whoami(«token»));
  for (const u of im.uploads()) {
    if (u.state === "committed") continue;
    im.abort(u.id);
    out.push(`aborted ${u.id}`);
  }
  const exercises = new Map();
  const exerciseId = (name) => {
    if (!exercises.has(name)) {
      let id = null;
      try {
        id = s.call((token) => client.@@ll_exercise_find(«token, name»)).id;
      } catch (e) {
        if (!(e instanceof liftlog.NotFound) && !(e instanceof liftlog.Invalid)) throw e;
      }
      exercises.set(name, id);
    }
    return exercises.get(name);
  };
  let imported = 0;
  for (const { key, day, title, sets } of parse(lines.slice(1))) {
    let found = null;
    try {
      found = s.call((token) => client.@@ll_workout_find(«token, me, key»));
    } catch (e) {
      if (e instanceof liftlog.Invalid) {
        out.push(`${key}: invalid`);
        continue;
      }
      if (!(e instanceof liftlog.NotFound)) throw e;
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
    const workout = im.run(day, title, key, sets.map((x) => [exercises.get(x.name), x.grams, x.reps]));
    if (workout === null) {
      out.push(`${key}: invalid`);
    } else if (workout === 0) {
      out.push(`${key}: failed`);
    } else {
      out.push(`${key}: imported as ${workout}`);
      imported++;
    }
  }
  out.push(`imported ${imported}`);
}
process.stdout.write(out.map((x) => x + "\n").join(""));
