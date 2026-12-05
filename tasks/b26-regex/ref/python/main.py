import sys

ALL = (1 << 26) - 1


class NFA:
    def __init__(self, pat):
        self.mask, self.out, self.eps = [], [], []
        self.pat, self.pos = pat + "\0", 0
        self.start, self.accept = self.alt()

    def node(self, mask=0, out=-1):
        self.mask.append(mask)
        self.out.append(out)
        self.eps.append([])
        return len(self.mask) - 1

    def alt(self):
        f = self.seq()
        while self.pat[self.pos] == "|":
            self.pos += 1
            g = self.seq()
            s, e = self.node(), self.node()
            self.eps[s] += [f[0], g[0]]
            self.eps[f[1]].append(e)
            self.eps[g[1]].append(e)
            f = (s, e)
        return f

    def seq(self):
        s = e = self.node()
        while self.pat[self.pos] not in "|)\0":
            g = self.piece()
            self.eps[e].append(g[0])
            e = g[1]
        return s, e

    def piece(self):
        s, e = self.atom()
        q = self.pat[self.pos]
        if q in "*+?":
            self.pos += 1
        if q == "*":
            s2, e2 = self.node(), self.node()
            self.eps[s2] += [s, e2]
            self.eps[e] += [s, e2]
            return s2, e2
        if q == "+":
            e2 = self.node()
            self.eps[e] += [s, e2]
            return s, e2
        if q == "?":
            s2 = self.node()
            self.eps[s2] += [s, e]
            return s2, e
        return s, e

    def atom(self):
        c = self.pat[self.pos]
        self.pos += 1
        if c == "(":
            f = self.alt()
            self.pos += 1
            return f
        if c == ".":
            m = ALL
        elif c != "[":
            m = 1 << (ord(c) - 97)
        else:
            neg = self.pat[self.pos] == "^"
            self.pos += neg
            m = 0
            while self.pat[self.pos] != "]":
                lo = hi = ord(self.pat[self.pos]) - 97
                if self.pat[self.pos + 1] == "-":
                    hi = ord(self.pat[self.pos + 2]) - 97
                    self.pos += 2
                self.pos += 1
                m |= (1 << (hi + 1)) - (1 << lo)
            self.pos += 1
            m = ALL & ~m if neg else m
        e = self.node()
        return self.node(m, e), e

    def closure(self, states):
        seen, stack = set(states), list(states)
        while stack:
            for t in self.eps[stack.pop()]:
                if t not in seen:
                    seen.add(t)
                    stack.append(t)
        return seen

    def search(self, s):
        for i in range(len(s) + 1):
            cur = self.closure([self.start])
            best = i if self.accept in cur else -1
            for j in range(i, len(s)):
                bit = 1 << (ord(s[j]) - 97)
                cur = self.closure([self.out[t] for t in cur if self.mask[t] & bit])
                if not cur:
                    break
                if self.accept in cur:
                    best = j + 1
            if best >= 0:
                return f"{i} {best}"
        return "none"


lines = sys.stdin.read().split("\n")
print("\n".join(NFA(lines[2 * k + 1]).search(lines[2 * k + 2]) for k in range(int(lines[0]))))
