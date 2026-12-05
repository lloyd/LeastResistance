import sys

import docweave


def select(client, doc, sel):
    if sel == "root":
        return client.@@dw_root(«doc»)
    key, _, value = sel.partition("=")
    found = client.@@dw_find(«doc, key, value»)
    return found[0] if found else None


def run(client, doc, line):
    f = line.split(" ")
    op = f[0]
    node = select(client, doc, f[1])
    if node is None:
        return ["no match"]
    if op == "show":
        text = client.@@dw_render(«doc, node»)
        return text.splitlines() if text else ["(empty)"]
    if op == "path":
        kinds = []
        while node:
            kinds.append(client.@@dw_kind(«doc, node»))
            node = client.@@dw_parent(«doc, node»)
        return ["/".join(reversed(kinds))]
    if op == "attrs":
        pairs = client.@@dw_attrs(«doc, node»)
        return [" ".join(f"{k}={v}" for k, v in pairs) or "(none)"]
    if op == "set":
        key, _, value = f[2].partition("=")
        client.@@dw_set_attr(«doc, node, key, value»)
        return ["ok"]
    if op == "unset":
        client.@@dw_del_attr(«doc, node, f[2]»)
        return ["ok"]
    rest = line.split(" ", 2)[2] if len(f) > 2 else ""
    if op == "text":
        client.@@dw_set_text(«doc, node, rest»)
        return ["ok"]
    if op == "add":
        return [str(client.@@dw_insert_para(«doc, node, -1, rest»))]
    if op == "drop":
        return [f"dropped {client.@@dw_delete(«doc, node»)}"]
    if op == "move":
        target = select(client, doc, f[2])
        if target is None:
            return ["no match"]
        client.@@dw_move(«doc, node, target, int(f[3])»)
        return ["ok"]
    style, n = f[2], 0
    for kid in client.@@dw_children(«doc, node»):
        if client.@@dw_kind(«doc, kid») == "span" and client.@@dw_style_of(«doc, kid») != style:
            client.@@dw_restyle(«doc, kid, style»)
            n += 1
    return [f"restyled {n}"]


def main():
    lines = sys.stdin.read().splitlines()
    doc = lines[0].split()[1]
    client = docweave.connect()
    out = []
    for line in lines[1:]:
        try:
            out += run(client, doc, line)
        except docweave.Error as e:
            out.append(e.kind)
    sys.stdout.write("".join(x + "\n" for x in out))


main()
