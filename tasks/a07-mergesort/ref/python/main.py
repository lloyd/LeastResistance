import sys

a = list(map(int, sys.stdin.buffer.read().split()[1:]))
n, inv, width = len(a), 0, 1
while width < n:
    b = []
    for lo in range(0, n, 2 * width):
        left, right = a[lo:lo + width], a[lo + width:lo + 2 * width]
        i = j = 0
        while i < len(left) and j < len(right):
            if right[j] < left[i]:
                b.append(right[j])
                inv += len(left) - i
                j += 1
            else:
                b.append(left[i])
                i += 1
        b += left[i:] + right[j:]
    a, width = b, width * 2
print(inv)
print(" ".join(map(str, a)))
