import sys

import liftlog

RANK = {"owner": 0, "admin": 1, "member": 2}


def roster(client, token, name):
    try:
        club = client.@@ll_club_find(«token, name»)
    except (liftlog.NotFound, liftlog.Invalid):
        return [f"{name}: no such club"]
    rows, cursor = [], ""
    while True:
        members, cursor = client.@@ll_club_members(«token, club.id, cursor, 50»)
        ids = [m.athlete for m in members]
        handles = {a.id: a.handle for a in client.@@ll_athletes_get_many(«token, ids»)}
        rows += [(RANK[m.role], handles[m.athlete], m.role, m.since) for m in members]
        if not cursor:
            break
    rows.sort()
    return [f"{name}: {len(rows)}"] + [f"{role} {handle} {since}" for _, handle, role, since in rows]


def main():
    lines = sys.stdin.read().splitlines()
    _, handle, password = lines[0].split()
    client = liftlog.connect()
    try:
        token = client.@@ll_login(«handle, password»)
    except liftlog.Denied:
        print("login denied")
        return
    out = []
    for line in lines[1:]:
        f = line.split()
        if len(f) == 2 and f[0] == "club":
            out += roster(client, token, f[1])
    sys.stdout.write("".join(x + "\n" for x in out))


main()
