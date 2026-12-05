import sys

import liftlog


class Script:
    """Runs club commands as whoever logged in last."""

    def __init__(self, client):
        self.client = client
        self.token, self.me, self.ids = None, 0, {}

    def login(self, handle, password):
        try:
            self.token = self.client.@@ll_login(«handle, password»)
        except liftlog.Denied:
            self.token = None
            return [f"{handle}: login denied"]
        self.me = self.client.@@ll_whoami(«self.token»)
        return []

    def athlete(self, handle):
        """The athlete's id, or 0 if no athlete has the handle."""
        if handle not in self.ids:
            try:
                self.ids[handle] = self.client.@@ll_athlete_find(«self.token, handle»).id
            except (liftlog.NotFound, liftlog.Invalid):
                self.ids[handle] = 0
        return self.ids[handle]

    def run(self, cmd, name, args):
        if self.token is None:
            return [f"{name}: no session"]
        client, token = self.client, self.token
        try:
            club = client.@@ll_club_find(«token, name»)
        except (liftlog.NotFound, liftlog.Invalid):
            return [f"{name}: no such club"]
        if cmd == "invite":
            return [f"{name}: {x}" for x in self.invite(club, args)]
        if cmd == "staff":
            return [f"{name}: {x}" for x in self.staff(club, args)]
        return [f"{name}: {self.single(cmd, club, args)}"]

    def single(self, cmd, club, args):
        client, token = self.client, self.token
        if cmd == "join":
            try:
                client.@@ll_club_join(«token, club.id»)
                return "joined"
            except liftlog.Denied:
                return "not invited"
            except liftlog.Conflict:
                return "already a member"
        if cmd == "leave":
            try:
                client.@@ll_club_leave(«token, club.id»)
                return "left"
            except liftlog.NotFound:
                return "not a member"
            except liftlog.Conflict:
                return "owner cannot leave"
        who = args[0]
        a = self.athlete(who)
        if not a:
            return f"{who} unknown"
        if cmd == "kick":
            try:
                client.@@ll_club_kick(«token, club.id, a»)
                return f"removed {who}"
            except liftlog.NotFound:
                return f"{who} not a member"
            except liftlog.Denied:
                return f"may not remove {who}"
            except liftlog.Conflict:
                return f"{who} is the owner"
        try:
            client.@@ll_club_transfer(«token, club.id, a»)
            return f"handed to {who}"
        except liftlog.NotFound:
            return f"{who} not a member"
        except liftlog.Denied:
            return "not the owner"
        except liftlog.Conflict:
            return "already yours"

    def invite(self, club, handles):
        client, token = self.client, self.token
        try:
            role = client.@@ll_club_role(«token, club.id, self.me»)
        except liftlog.NotFound:
            role = ""
        if role not in ("owner", "admin"):
            return ["not an admin"]
        out = []
        for who in handles:
            a = self.athlete(who)
            if not a:
                out.append(f"{who} unknown")
                continue
            try:
                client.@@ll_club_invite(«token, club.id, a»)
                out.append(f"invited {who}")
            except liftlog.Conflict:
                out.append(f"{who} already in")
        return out

    def staff(self, club, handles):
        client, token = self.client, self.token
        if club.owner != self.me:
            return ["not the owner"]
        roles, cursor = {}, ""
        while True:
            page, cursor = client.@@ll_club_members(«token, club.id, cursor, 50»)
            roles.update((m.athlete, m.role) for m in page)
            if not cursor:
                break
        out, wanted = [], set()
        for who in handles:
            a = self.athlete(who)
            if not a:
                out.append(f"{who} unknown")
            elif a == self.me:
                out.append(f"{who} is the owner")
            elif a not in roles:
                out.append(f"{who} not a member")
            else:
                wanted.add(a)
                if roles[a] == "member":
                    client.@@ll_club_set_role(«token, club.id, a, "admin"»)
                    roles[a] = "admin"
                    out.append(f"promoted {who}")
        drop = sorted(a for a, r in roles.items() if r == "admin" and a not in wanted)
        handle_of = {}
        for i in range(0, len(drop), 50):
            ids = drop[i:i + 50]
            handle_of.update((x.id, x.handle) for x in client.@@ll_athletes_get_many(«token, ids»))
        for a in sorted(drop, key=lambda a: handle_of[a]):
            client.@@ll_club_set_role(«token, club.id, a, "member"»)
            roles[a] = "member"
            out.append(f"demoted {handle_of[a]}")
        out.append(f"{sum(1 for r in roles.values() if r == 'admin')} admins")
        return out


def main():
    s = Script(liftlog.connect())
    out = []
    for line in sys.stdin.read().splitlines():
        f = line.split()
        if not f:
            continue
        if f[0] == "login":
            out += s.login(f[1], f[2])
        else:
            out += s.run(f[0], f[1], f[2:])
    sys.stdout.write("".join(x + "\n" for x in out))


main()
