import sys

import docweave

PAGE = 50


def names(client, lines):
    for line in lines:
        if line != "*":
            yield line
            continue
        after = ""
        while True:
            page = client.@@dw_docs(«after, PAGE»)
            yield from page
            if len(page) < PAGE:
                break
            after = page[-1]


def walk(client, name):
    steps, after = [], 0
    while True:
        page = client.@@dw_walk(«name, after, PAGE»)
        steps += page
        if len(page) < PAGE:
            return steps
        after = page[-1][0]


def outline(client, name, out):
    try:
        steps = walk(client, name)
    except docweave.Invalid:
        out.append(f"{name}: invalid")
        return
    except docweave.NotFound:
        out.append(f"{name}: not_found")
        return
    out.append(f"{name}: {len(steps)} nodes")
    numbers, last, rows, paras = [], {}, [], {}
    for node, depth, kind in steps:
        last[depth] = (node, kind)
        if kind == "section":
            del numbers[depth:]
            if len(numbers) == depth:
                numbers[-1] += 1
            else:
                numbers.append(1)
            rows.append((node, ".".join(map(str, numbers)), client.@@dw_text_of(«name, node»)))
        elif kind == "para":
            parent, parent_kind = last[depth - 1]
            if parent_kind == "section":
                paras[parent] = paras.get(parent, 0) + 1
    out.extend(f"{number} {title} ({paras.get(node, 0)})" for node, number, title in rows)


def main():
    client = docweave.connect()
    out = []
    for name in names(client, sys.stdin.read().splitlines()):
        outline(client, name, out)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
