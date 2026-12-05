import sys

ABC = "abcdefghijklmnopqrstuvwxyz"


def new():
    return [{}, 0, False]


def find(p):
    n = root
    for ch in p:
        n = n[0].get(ch)
        if n is None:
            return None
    return n


def remove(p, k):
    global nodes
    n = root
    for ch in p:
        n[1] -= k
        c = n[0][ch]
        if c[1] == k:
            stack = [c]
            while stack:
                m = stack.pop()
                nodes -= 1
                stack.extend(m[0].values())
            del n[0][ch]
            return
        n = c
    n[1] -= k
    n[2] = False


def ser(n, parts):
    for ch in ABC:
        c = n[0].get(ch)
        if c is not None:
            parts.append(ch + "*" if c[2] else ch)
            if c[0]:
                parts.append("(")
                ser(c, parts)
                parts.append(")")
    return parts


root, nodes, out = new(), 1, []
lines = sys.stdin.read().split("\n")
for line in lines[1:int(lines[0]) + 1]:
    op = line.split(" ")
    if op[0] == "insert":
        n = find(op[1])
        if n is not None and n[2]:
            out.append("exists")
            continue
        n = root
        for ch in op[1]:
            n[1] += 1
            if ch not in n[0]:
                n[0][ch] = new()
                nodes += 1
            n = n[0][ch]
        n[1] += 1
        n[2] = True
        out.append("added")
    elif op[0] == "delete":
        n = find(op[1])
        if n is None or not n[2]:
            out.append("missing")
        else:
            remove(op[1], 1)
            out.append("deleted")
    elif op[0] in ("prune", "count"):
        p = op[1] if len(op) > 1 else ""
        n = find(p)
        k = n[1] if n else 0
        if op[0] == "prune" and k:
            if p:
                remove(p, k)
            else:
                root, nodes = new(), 1
        out.append(str(k))
    elif op[0] == "list":
        k, p = int(op[1]), op[2] if len(op) > 2 else ""
        n, words = find(p), []
        stack = [(n, p)] if n else []
        while stack and len(words) < k:
            m, s = stack.pop()
            if m[2]:
                words.append(s)
            for ch in reversed(ABC):
                if ch in m[0]:
                    stack.append((m[0][ch], s + ch))
        out.append(" ".join(words) or "none")
    elif op[0] == "nodes":
        out.append(str(nodes))
    else:
        out.append(("trie: " + "".join(ser(root, []))).rstrip())
print("\n".join(out))
