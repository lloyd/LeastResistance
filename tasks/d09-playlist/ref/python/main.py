import sys


def main():
    lines = sys.stdin.buffer.read().decode().split("\n")
    q = int(lines[0])
    # A list would make every lookup by name and every insertion in the middle
    # O(n); links keyed by name make each command O(1). "" is the sentinel
    # before the first track and after the last.
    nxt, prv = {"": ""}, {"": ""}
    out = []
    for line in lines[1:1 + q]:
        cmd = line.split()
        op, x = cmd[0], cmd[1]
        if op == "show":
            seen = []
            k = int(cmd[2])
            while x and len(seen) < k:
                seen.append(x)
                x = nxt[x]
            out.append(" ".join(seen))
            continue
        if op == "add":
            y = prv[""]
        elif op == "ins":
            y = cmd[2]
        else:
            if op == "mv" and prv[x] == cmd[2]:
                continue
            p, z = prv.pop(x), nxt.pop(x)
            nxt[p], prv[z] = z, p
            if op == "del":
                continue
            y = cmd[2] if op == "mv" else ""
        z = nxt[y]
        nxt[y], prv[x], nxt[x], prv[z] = x, y, z, x
    x = nxt[""]
    items = []
    while x:
        items.append(x)
        x = nxt[x]
    out.append(str(len(items)))
    out.extend(items)
    out.append("")
    sys.stdout.write("\n".join(out))


main()
