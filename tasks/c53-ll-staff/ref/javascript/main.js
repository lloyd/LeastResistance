"use strict";
const liftlog = require("./liftlog");

// Runs club commands as whoever logged in last.
class Script {
  constructor(client) {
    this.client = client;
    this.token = null;
    this.me = 0;
    this.ids = new Map();
  }

  login(handle, password) {
    try {
      this.token = this.client.@@ll_login(«handle, password»);
    } catch (e) {
      if (!(e instanceof liftlog.Denied)) throw e;
      this.token = null;
      return [`${handle}: login denied`];
    }
    this.me = this.client.@@ll_whoami(«this.token»);
    return [];
  }

  // The athlete's id, or 0 if no athlete has the handle.
  athlete(handle) {
    if (!this.ids.has(handle)) {
      let id = 0;
      try {
        id = this.client.@@ll_athlete_find(«this.token, handle»).id;
      } catch (e) {
        if (!(e instanceof liftlog.NotFound) && !(e instanceof liftlog.Invalid)) throw e;
      }
      this.ids.set(handle, id);
    }
    return this.ids.get(handle);
  }

  run(cmd, name, args) {
    if (this.token === null) return [`${name}: no session`];
    let club;
    try {
      club = this.client.@@ll_club_find(«this.token, name»);
    } catch (e) {
      if (e instanceof liftlog.NotFound || e instanceof liftlog.Invalid) return [`${name}: no such club`];
      throw e;
    }
    let lines;
    if (cmd === "invite") lines = this.invite(club, args);
    else if (cmd === "staff") lines = this.staff(club, args);
    else lines = [this.single(cmd, club, args)];
    return lines.map((x) => `${name}: ${x}`);
  }

  // Runs fn and returns the message for the kind of failure it ended with, or done.
  outcome(fn, done, messages) {
    try {
      fn();
      return done;
    } catch (e) {
      for (const [cls, msg] of messages) if (e instanceof cls) return msg;
      throw e;
    }
  }

  single(cmd, club, args) {
    const { client, token } = this;
    if (cmd === "join") {
      return this.outcome(() => client.@@ll_club_join(«token, club.id»), "joined", [
        [liftlog.Denied, "not invited"],
        [liftlog.Conflict, "already a member"],
      ]);
    }
    if (cmd === "leave") {
      return this.outcome(() => client.@@ll_club_leave(«token, club.id»), "left", [
        [liftlog.NotFound, "not a member"],
        [liftlog.Conflict, "owner cannot leave"],
      ]);
    }
    const who = args[0];
    const a = this.athlete(who);
    if (a === 0) return `${who} unknown`;
    if (cmd === "kick") {
      return this.outcome(() => client.@@ll_club_kick(«token, club.id, a»), `removed ${who}`, [
        [liftlog.NotFound, `${who} not a member`],
        [liftlog.Denied, `may not remove ${who}`],
        [liftlog.Conflict, `${who} is the owner`],
      ]);
    }
    return this.outcome(() => client.@@ll_club_transfer(«token, club.id, a»), `handed to ${who}`, [
      [liftlog.NotFound, `${who} not a member`],
      [liftlog.Denied, "not the owner"],
      [liftlog.Conflict, "already yours"],
    ]);
  }

  invite(club, handles) {
    const { client, token } = this;
    let role = "";
    try {
      role = client.@@ll_club_role(«token, club.id, this.me»);
    } catch (e) {
      if (!(e instanceof liftlog.NotFound)) throw e;
    }
    if (role !== "owner" && role !== "admin") return ["not an admin"];
    const out = [];
    for (const who of handles) {
      const a = this.athlete(who);
      if (a === 0) {
        out.push(`${who} unknown`);
        continue;
      }
      out.push(this.outcome(() => client.@@ll_club_invite(«token, club.id, a»), `invited ${who}`, [
        [liftlog.Conflict, `${who} already in`],
      ]));
    }
    return out;
  }

  staff(club, handles) {
    const { client, token } = this;
    if (club.owner !== this.me) return ["not the owner"];
    const roles = new Map();
    let cursor = "";
    do {
      let page;
      [page, cursor] = client.@@ll_club_members(«token, club.id, cursor, 50»);
      for (const m of page) roles.set(m.athlete, m.role);
    } while (cursor !== "");
    const out = [];
    const wanted = new Set();
    for (const who of handles) {
      const a = this.athlete(who);
      if (a === 0) {
        out.push(`${who} unknown`);
      } else if (a === this.me) {
        out.push(`${who} is the owner`);
      } else if (!roles.has(a)) {
        out.push(`${who} not a member`);
      } else {
        wanted.add(a);
        if (roles.get(a) === "member") {
          client.@@ll_club_set_role(«token, club.id, a, "admin"»);
          roles.set(a, "admin");
          out.push(`promoted ${who}`);
        }
      }
    }
    const drop = [...roles].filter(([a, r]) => r === "admin" && !wanted.has(a)).map(([a]) => a);
    drop.sort((x, y) => x - y);
    const handleOf = new Map();
    for (let i = 0; i < drop.length; i += 50) {
      const ids = drop.slice(i, i + 50);
      for (const x of client.@@ll_athletes_get_many(«token, ids»)) handleOf.set(x.id, x.handle);
    }
    drop.sort((x, y) => (handleOf.get(x) < handleOf.get(y) ? -1 : 1));
    for (const a of drop) {
      client.@@ll_club_set_role(«token, club.id, a, "member"»);
      roles.set(a, "member");
      out.push(`demoted ${handleOf.get(a)}`);
    }
    out.push(`${[...roles.values()].filter((r) => r === "admin").length} admins`);
    return out;
  }
}

const s = new Script(liftlog.connect());
const out = [];
for (const line of require("fs").readFileSync(0, "utf8").split("\n")) {
  const f = line.trim().split(/\s+/);
  if (f[0] === "") continue;
  if (f[0] === "login") out.push(...s.login(f[1], f[2]));
  else out.push(...s.run(f[0], f[1], f.slice(2)));
}
process.stdout.write(out.map((x) => x + "\n").join(""));
