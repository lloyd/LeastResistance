import re
import sys

import docweave

STYLES = {"*": "bold", "_": "italic", "`": "code"}
ORDERED = re.compile(r"\d+\. ")


def segments(text):
    out, plain, i = [], "", 0
    while i < len(text):
        ch = text[i]
        j = text.find(ch, i + 1) if ch in STYLES else -1
        if j > i + 1:
            if plain:
                out.append(("plain", plain))
                plain = ""
            out.append((STYLES[ch], text[i + 1:j]))
            i = j + 1
        else:
            plain += ch
            i += 1
    if plain:
        out.append(("plain", plain))
    return out


def classify(line):
    level = len(line) - len(line.lstrip("#"))
    if level and line[level:level + 1] == " ":
        return "heading", (level, line[level + 1:])
    if line.startswith("- "):
        return "bullet", line[2:]
    m = ORDERED.match(line)
    if m:
        return "ordered", line[m.end():]
    if len(line) >= 4 and line.startswith("| ") and line.endswith(" |"):
        return "row", line[2:-2].split(" | ")
    if line.startswith("@") and "=" in line:
        return "attr", line[1:].split("=", 1)
    return "para", line


class Import:
    def __init__(self, builder):
        self.b = builder
        self.sections = 0
        self.block = None

    def inline(self, kind, text):
        segs = segments(text)
        if len(segs) == 1 and segs[0][0] == "plain":
            t = segs[0][1]
            if kind == "para":
                self.b.@@dw_para(«t»)
            elif kind == "item":
                self.b.@@dw_item(«t»)
            else:
                self.b.@@dw_cell(«t»)
            return
        if kind == "para":
            self.b.@@dw_open_para()
        elif kind == "item":
            self.b.@@dw_open_item()
        else:
            self.b.@@dw_open_cell()
        for style, t in segs:
            if style == "plain":
                self.b.@@dw_plain(«t»)
            else:
                self.b.@@dw_styled(«t, style»)
        if kind == "para":
            self.b.@@dw_close_para()
        elif kind == "item":
            self.b.@@dw_close_item()
        else:
            self.b.@@dw_close_cell()

    def end_block(self):
        if self.block == "row":
            self.b.@@dw_close_table()
        elif self.block:
            self.b.@@dw_close_list()
        self.block = None

    def line(self, kind, arg):
        b = self.b
        if kind == "attr":
            key, value = arg
            b.@@dw_attr(«key, value»)
            return
        if kind in ("bullet", "ordered", "row"):
            if self.block != kind:
                self.end_block()
                if kind == "row":
                    b.@@dw_open_table(«len(arg)»)
                else:
                    b.@@dw_open_list(«kind == "ordered"»)
                self.block = kind
            if kind == "row":
                b.@@dw_open_row()
                for cell in arg:
                    self.inline("cell", cell)
                b.@@dw_close_row()
            else:
                self.inline("item", arg)
            return
        self.end_block()
        if kind == "heading":
            level, title = arg
            while self.sections >= level:
                b.@@dw_close_section()
                self.sections -= 1
            b.@@dw_open_section(«title»)
            self.sections += 1
        else:
            self.inline("para", arg)

    def finish(self):
        self.end_block()
        for _ in range(self.sections):
            self.b.@@dw_close_section()
        return self.b.@@dw_commit()


def main():
    client = docweave.connect()
    out = []
    name, imp = None, None
    for n, line in enumerate(sys.stdin.read().splitlines(), 1):
        if name is None:
            name = line.split(" ", 1)[1]
            try:
                imp = Import(client.@@dw_begin(«name»))
            except docweave.Error as e:
                out.append(f"{name}: {e.kind} at line {n}")
                imp = None
            continue
        if line == "end":
            if imp:
                try:
                    out.append(f"{name}: {imp.finish()} nodes")
                except docweave.Error as e:
                    out.append(f"{name}: {e.kind} at line {n}")
                    imp.b.@@dw_abandon()
            name = None
        elif imp:
            try:
                imp.line(*classify(line))
            except docweave.Error as e:
                out.append(f"{name}: {e.kind} at line {n}")
                imp.b.@@dw_abandon()
                imp = None
    sys.stdout.write("".join(x + "\n" for x in out))


main()
