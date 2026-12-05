import sys

UPPER = {c: c - 32 for c in range(ord("a"), ord("z") + 1)}
LOWER = {c: c + 32 for c in range(ord("A"), ord("Z") + 1)}


def run(cmd):
    head, _, text = cmd.partition("\t")
    op, *args = head.split(" ")
    args = [int(a) for a in args]
    if op == "len":
        units = len(text) + sum(1 for c in text if ord(c) > 0xFFFF)
        return f"{len(text.encode())} {len(text)} {units}"
    if op == "rev":
        return text[::-1]
    # str.upper and str.lower follow Unicode, which would change ß, ſ, İ and more.
    if op == "upper":
        return text.translate(UPPER)
    if op == "lower":
        return text.translate(LOWER)
    if op == "sub":
        return text[args[0]:args[0] + args[1]]
    if op == "trunc":
        return text.encode()[:args[0]].decode("utf-8", "ignore")
    if op == "at":
        return f"U+{ord(text[args[0]]):04X}" if args[0] < len(text) else "none"
    if op == "pad":
        return text.rjust(args[0], ".")
    needle, _, hay = text.partition("\t")
    return str(hay.find(needle))


def main():
    # Text-mode stdin would turn carriage returns into line feeds, and splitlines
    # breaks at U+2028 and friends: only b"\n" ends a line here.
    lines = sys.stdin.buffer.read().decode().split("\n")
    out = "".join(run(c) + "\n" for c in lines[1:1 + int(lines[0])])
    sys.stdout.buffer.write(out.encode())


main()
