import sys


def main():
    data = sys.stdin.buffer.read().split(b"\n")
    n, q = map(int, data[0].split())
    log = max(1, (n - 1).bit_length())
    size = 1 << log
    sm = [0] * (2 * size)
    mn = [1 << 62] * (2 * size)
    tag = [None] * (2 * size)
    ln = [0] * (2 * size)
    for k in range(1, 2 * size):
        ln[k] = size >> (k.bit_length() - 1)
    sm[size:size + n] = mn[size:size + n] = [int(x) for x in data[1].split()]
    for k in range(size - 1, 0, -1):
        sm[k], mn[k] = sm[2 * k] + sm[2 * k + 1], min(mn[2 * k], mn[2 * k + 1])

    def apply(k, s, v):
        if s:
            sm[k] = v * ln[k]
            mn[k] = v
            tag[k] = (True, v)
        else:
            sm[k] += v * ln[k]
            mn[k] += v
            t = tag[k]
            tag[k] = (t[0], t[1] + v) if t else (False, v)

    out = []
    for line in data[2:2 + q]:
        op, a, b, *v = line.split()
        l, r = int(a) + size, int(b) + 1 + size
        for i in range(log, 0, -1):
            k = l >> i
            t = tag[k]
            if t:
                apply(2 * k, *t)
                apply(2 * k + 1, *t)
                tag[k] = None
            k = (r - 1) >> i
            t = tag[k]
            if t:
                apply(2 * k, *t)
                apply(2 * k + 1, *t)
                tag[k] = None
        if op == b"add" or op == b"set":
            s, x, l0, r0 = op == b"set", int(v[0]), l, r
            while l < r:
                if l & 1:
                    apply(l, s, x)
                    l += 1
                if r & 1:
                    r -= 1
                    apply(r, s, x)
                l >>= 1
                r >>= 1
            for i in range(1, log + 1):
                k = l0 >> i
                if k << i < l0:
                    sm[k], mn[k] = sm[2 * k] + sm[2 * k + 1], min(mn[2 * k], mn[2 * k + 1])
                k = (r0 - 1) >> i
                if (k + 1) << i > r0:
                    sm[k], mn[k] = sm[2 * k] + sm[2 * k + 1], min(mn[2 * k], mn[2 * k + 1])
        else:
            s, m = 0, 1 << 62
            while l < r:
                if l & 1:
                    s += sm[l]
                    m = min(m, mn[l])
                    l += 1
                if r & 1:
                    r -= 1
                    s += sm[r]
                    m = min(m, mn[r])
                l >>= 1
                r >>= 1
            out.append(s if op == b"sum" else m)
    sys.stdout.write("".join(f"{x}\n" for x in out))


main()
