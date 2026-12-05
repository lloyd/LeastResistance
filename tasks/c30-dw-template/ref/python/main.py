import sys

import docweave


def add(client, doc, slot, lines, rows):
    found = client.@@dw_find(«doc, "slot", slot»)
    if not found:
        return f"{slot}: no match"
    b = client.@@dw_graft(«doc, found[0], -1»)
    try:
        for line in lines:
            if rows:
                b.@@dw_open_row()
                for cell in line.split(" | "):
                    b.@@dw_cell(«cell»)
                b.@@dw_close_row()
            else:
                b.@@dw_item(«line»)
        last = b.@@dw_last_id()
        made = b.@@dw_commit()
    except docweave.Error:
        b.@@dw_abandon()
        raise
    return f"{slot}: added {made}, last {last}"


def fill(client, doc, slot, text):
    found = client.@@dw_find(«doc, "slot", slot»)
    if not found:
        return f"{slot}: no match"
    for node in found:
        client.@@dw_set_text(«doc, node, text»)
    return f"{slot}: filled {len(found)}"


def main():
    lines = sys.stdin.read().splitlines()
    client = docweave.connect()
    out = []
    doc, live, i = None, False, 0
    while i < len(lines):
        line = lines[i]
        f = line.split(" ")
        i += 1
        block = []
        if f[0] in ("rows", "items"):
            while lines[i] != "end":
                block.append(lines[i])
                i += 1
            i += 1
        if f[0] == "use":
            doc, live = f[3], True
            try:
                client.@@dw_copy(«f[1], doc»)
            except docweave.Error as e:
                out.append(f"{doc}: {e.kind}")
                live = False
            continue
        if not live:
            continue
        if f[0] == "done":
            out.append(f"{doc}: {client.@@dw_size(«doc»)} nodes")
            root = client.@@dw_root(«doc»)
            out += client.@@dw_render(«doc, root»).splitlines()
            live = False
            continue
        slot = f[1]
        try:
            if f[0] == "fill":
                out.append(fill(client, doc, slot, line.split(" ", 2)[2]))
            else:
                out.append(add(client, doc, slot, block, f[0] == "rows"))
        except docweave.Error as e:
            out.append(f"{slot}: {e.kind}")
    sys.stdout.write("".join(x + "\n" for x in out))


main()
