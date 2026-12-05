import sys

import docweave


def plan_for(body):
    def plan(b):
        section = listing = False
        for line in body:
            if line.startswith("- "):
                if not listing:
                    b.@@dw_open_list(«False»)
                    listing = True
                text = line[2:]
                b.@@dw_item(«text»)
                continue
            if line.startswith("@") and "=" in line:
                key, _, value = line[1:].partition("=")
                b.@@dw_attr(«key, value»)
                continue
            if listing:
                b.@@dw_close_list()
                listing = False
            if line.startswith("# "):
                if section:
                    b.@@dw_close_section()
                title = line[2:]
                b.@@dw_open_section(«title»)
                section = True
            else:
                b.@@dw_para(«line»)
        if listing:
            b.@@dw_close_list()
        if section:
            b.@@dw_close_section()
    return plan


def make(client, name, body):
    last = None
    for attempt in range(1, 4):
        try:
            made = client.@@dw_build(«name, plan_for(body)»)
            return f"{name}: {made} nodes, attempt {attempt}"
        except docweave.Error as e:
            if e.kind not in ("broken", "busy"):
                return f"{name}: {e.kind}"
            last = e.kind
    return f"{name}: gave up ({last})"


def main():
    client = docweave.connect()
    out = []
    head, body = None, []
    for line in sys.stdin.read().splitlines():
        if head is None:
            head, body = line.split(" "), []
            continue
        if line != "end":
            body.append(line)
            continue
        op, name = head
        head = None
        if op == "redo":
            try:
                if client.@@dw_exists(«name»):
                    client.@@dw_drop(«name»)
            except docweave.Error as e:
                out.append(f"{name}: {e.kind}")
                continue
        out.append(make(client, name, body))
    sys.stdout.write("".join(x + "\n" for x in out))


main()
