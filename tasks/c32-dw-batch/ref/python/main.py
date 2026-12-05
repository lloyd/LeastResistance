import sys

import docweave


class NoMatch(Exception):
    kind = "no match"


def select(client, doc, sel):
    if sel == "root":
        return client.@@dw_root(«doc»)
    key, _, value = sel.partition("=")
    found = client.@@dw_find(«doc, key, value»)
    if not found:
        raise NoMatch()
    return found[0]


def add_rows(client, doc, node, lines):
    b = client.@@dw_graft(«doc, node, -1»)
    try:
        for line in lines:
            b.@@dw_open_row()
            for cell in line.split(" | "):
                b.@@dw_cell(«cell»)
            b.@@dw_close_row()
        for attempt in range(3):
            try:
                b.@@dw_commit()
                return
            except docweave.Error as e:
                if e.kind != "busy" or attempt == 2:
                    raise
    except docweave.Error:
        b.@@dw_abandon()
        raise


def step(client, doc, line, block):
    f = line.split(" ")
    node = select(client, doc, f[1])
    rest = line.split(" ", 2)[2] if len(f) > 2 else ""
    if f[0] == "add":
        client.@@dw_insert_para(«doc, node, -1, rest»)
    elif f[0] == "rows":
        add_rows(client, doc, node, block)
    elif f[0] == "title":
        client.@@dw_set_text(«doc, node, rest»)
    elif f[0] == "drop":
        client.@@dw_delete(«doc, node»)
    else:
        key, _, value = rest.partition("=")
        client.@@dw_set_attr(«doc, node, key, value»)


def job(client, doc, steps):
    # Edits go to a copy, so a failed job only has to throw the copy away
    # and the original keeps its id counter untouched.
    wip = doc + "_wip"
    try:
        client.@@dw_copy(«doc, wip»)
    except docweave.Error as e:
        return f"{doc}: {e.kind}"
    for k, (line, block) in enumerate(steps, 1):
        try:
            step(client, wip, line, block)
        except (docweave.Error, NoMatch) as e:
            client.@@dw_drop(«wip»)
            return f"{doc}: failed at step {k} ({e.kind})"
    size = client.@@dw_size(«wip»)
    client.@@dw_drop(«doc»)
    client.@@dw_rename(«wip, doc»)
    return f"{doc}: ok, {size} nodes"


def main():
    lines = sys.stdin.read().splitlines()
    client = docweave.connect()
    out = []
    i = 0
    while i < len(lines):
        doc, steps = lines[i].split(" ")[1], []
        i += 1
        while lines[i] != "done":
            line, block = lines[i], []
            i += 1
            if line.startswith("rows "):
                while lines[i] != "end":
                    block.append(lines[i])
                    i += 1
                i += 1
            steps.append((line, block))
        i += 1
        out.append(job(client, doc, steps))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
