import sys

lines = sys.stdin.read().split("\n")
cap, q = map(int, lines[0].split())
# Node 0 is the sentinel: nxt[0] is the most recently used entry, prv[0] the least.
keys, vals, prv, nxt = [0], [0], [0], [0]
where, out = {}, []


def unlink(i):
    nxt[prv[i]], prv[nxt[i]] = nxt[i], prv[i]


def to_front(i):
    prv[i], nxt[i] = 0, nxt[0]
    prv[nxt[0]] = i
    nxt[0] = i


def evict():
    while len(where) > cap:
        i = prv[0]
        unlink(i)
        del where[keys[i]]
        out.append(f"evict {keys[i]} {vals[i]}")


for line in lines[1:q + 1]:
    op = line.split()
    if op[0] == "put":
        k, v = int(op[1]), int(op[2])
        i = where.get(k)
        if i is None:
            i = where[k] = len(keys)
            keys.append(k)
            vals.append(v)
            prv.append(0)
            nxt.append(0)
        else:
            vals[i] = v
            unlink(i)
        to_front(i)
        evict()
    elif op[0] == "cap":
        cap = int(op[1])
        evict()
    elif op[0] == "dump":
        parts, i = ["cache:"], nxt[0]
        while i:
            parts.append(f"{keys[i]}={vals[i]}")
            i = nxt[i]
        out.append(" ".join(parts))
    else:
        i = where.get(int(op[1]))
        if i is None:
            out.append("miss")
        elif op[0] == "del":
            unlink(i)
            del where[keys[i]]
            out.append("deleted")
        else:
            if op[0] == "add":
                vals[i] += int(op[2])
            if op[0] != "peek":
                unlink(i)
                to_front(i)
            out.append(str(vals[i]))
sys.stdout.write("".join(s + "\n" for s in out))
