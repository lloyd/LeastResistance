def solve(inp: str) -> str:
    lines = inp.split("\n")
    root = [{}, 0, False]  # children, words in subtree, word ends here
    nodes, out = 1, []

    def find(p):
        n = root
        for ch in p:
            n = n[0].get(ch)
            if n is None:
                return None
        return n

    def size(n):
        total, stack = 0, [n]
        while stack:
            m = stack.pop()
            total += 1
            stack.extend(m[0].values())
        return total

    def remove(p, k):
        nonlocal nodes
        n = root
        for ch in p:
            n[1] -= k
            c = n[0][ch]
            if c[1] == k:
                nodes -= size(c)
                del n[0][ch]
                return
            n = c
        n[1] -= k
        if p:
            n[2] = False
        else:
            nodes = 1
            n[0].clear()

    def ser(n):
        s = []
        for ch in sorted(n[0]):
            c = n[0][ch]
            s.append(ch + ("*" if c[2] else "") + (f"({ser(c)})" if c[0] else ""))
        return "".join(s)

    for line in lines[1:1 + int(lines[0])]:
        op = line.split(" ")
        if op[0] == "insert":
            w = op[1]
            n = find(w)
            if n is not None and n[2]:
                out.append("exists")
                continue
            n = root
            for ch in w:
                n[1] += 1
                if ch not in n[0]:
                    n[0][ch] = [{}, 0, False]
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
                remove(p, k)
            out.append(str(k))
        elif op[0] == "list":
            k, p = int(op[1]), op[2] if len(op) > 2 else ""
            n, words = find(p), []
            stack = [(n, p)] if n else []
            while stack and len(words) < k:
                m, s = stack.pop()
                if m[2]:
                    words.append(s)
                for ch in sorted(m[0], reverse=True):
                    stack.append((m[0][ch], s + ch))
            out.append(" ".join(words) if words else "none")
        elif op[0] == "nodes":
            out.append(str(nodes))
        else:
            s = ser(root)
            out.append("trie: " + s if s else "trie:")
    return "".join(s + "\n" for s in out)


def fmt(ops):
    return f"{len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(["insert car", "insert cat", "insert cart", "insert dog", "count ca", "list 10 ca", "nodes", "dump"]),
        fmt(["insert a", "insert ab", "insert abc", "delete ab", "delete ab", "dump", "nodes", "prune ab",
             "dump", "count", "insert a", "list 5"]),
        fmt(["count", "list 3", "list 3 x", "nodes", "dump", "prune", "delete a", "insert zz", "prune zz", "nodes",
             "dump"]),
        fmt(["insert banana", "insert band", "insert ban", "insert bandana", "insert apple", "list 2 ban",
             "list 9 b", "count ban", "delete band", "nodes", "dump", "prune bana", "dump", "count b"]),
        fmt(["insert xyz", "insert xy", "insert x", "list 2", "prune xy", "list 2", "count x", "count xy",
             "delete x", "nodes", "dump", "insert xyz", "insert xyz", "dump"]),
    ]


def hidden(rng):
    cases = []
    for i in range(42):
        big = i >= 39
        q = 70000 if big else rng.choice([10, 30, 200, 2000, 10000])
        alpha = "abcdefghijklmnopqrstuvwxyz"[:rng.choice([2, 3, 5, 26])]
        maxlen = rng.choice([3, 8, 40])
        stems = ["".join(rng.choice(alpha) for _ in range(rng.randint(0, maxlen // 2))) for _ in range(30)]
        seen, ops, chars, listed, size = [], [], 0, 0, 0

        def word():
            if seen and rng.random() < 0.3:
                w = rng.choice(seen)
                return w[:rng.randint(1, len(w))]
            s = rng.choice(stems)
            w = s + "".join(rng.choice(alpha) for _ in range(rng.randint(1, maxlen)))
            return w[:maxlen]

        def prefix():
            r = rng.random()
            if r < 0.05 or not seen:
                return ""
            w = rng.choice(seen) if r < 0.8 else word()
            return w[:rng.randint(1, min(len(w), 3 if q > 1000 else len(w)))]

        def arg(p):
            return " " + p if p else ""

        while len(ops) < q:
            r = rng.random()
            if r < 0.45 and chars < 500000:
                w = word()
                ops.append(f"insert {w}")
                seen.append(w)
                chars += len(w)
                size += 1
            elif r < 0.6:
                ops.append(f"delete {rng.choice(seen) if seen and rng.random() < 0.8 else word()}")
            elif r < 0.62 or (r < 0.64 and q <= 200):
                p = prefix()
                if q > 1000 and len(p) < 2:
                    continue
                ops.append("prune" + arg(p))
            elif r < 0.78:
                ops.append("count" + arg(prefix()))
            elif r < 0.92:
                k = rng.choice([1, 2, 5, 20, 1000])
                if listed + k > 200000:
                    continue
                listed += k
                ops.append(f"list {k}" + arg(prefix()))
            elif r < 0.96:
                ops.append("nodes")
            elif size * maxlen < 20000 and (q <= 2000 or rng.random() < 0.01):
                ops.append("dump")
        cases.append(fmt(ops))
    return cases
