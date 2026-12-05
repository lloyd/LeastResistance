import sys


def main():
    lines = sys.stdin.buffer.read().split(b"\n")
    q = int(lines[0])
    # Splicing one string copies the whole text on every edit; two stacks that
    # meet at the cursor make every edit cost only the characters it touches.
    # The text after the cursor is kept reversed, its first character last.
    left, right = bytearray(), bytearray()
    out = []
    for line in lines[1:1 + q]:
        cmd = line[0]
        if cmd == 105:
            left += line[2:]
            continue
        k = int(line[2:])
        if cmd == 108:
            k = min(k, len(left))
            if k:
                right += left[-k:][::-1]
                del left[-k:]
        elif cmd == 114:
            k = min(k, len(right))
            if k:
                left += right[-k:][::-1]
                del right[-k:]
        elif cmd == 98:
            if k:
                del left[-k:]
        elif cmd == 100:
            if k:
                del right[-k:]
        else:
            k = min(k, len(right))
            out.append(right[len(right) - k:][::-1])
    right.reverse()
    out.append(left + right)
    out.append(b"")
    sys.stdout.buffer.write(b"\n".join(out))


main()
