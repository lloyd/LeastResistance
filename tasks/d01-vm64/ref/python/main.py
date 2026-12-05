import re
import sys
from dataclasses import dataclass, field

WORD_BITS = 64
WORD_MASK = (1 << WORD_BITS) - 1
WORD_MIN = -(1 << (WORD_BITS - 1))
WORD_MAX = (1 << (WORD_BITS - 1)) - 1
HEX_DIGITS = WORD_BITS // 4

MEMORY_SIZE = 256
STACK_LIMIT = 256
CALL_LIMIT = 64
STEP_LIMIT = 100000

NAME_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*\Z")
DEC_RE = re.compile(r"-?[0-9]+\Z")
HEX_RE = re.compile(r"0x[0-9A-Fa-f]+\Z")


def wrap(value):
    value &= WORD_MASK
    return value - (1 << WORD_BITS) if value > WORD_MAX else value


def to_unsigned(value):
    return value & WORD_MASK


def trunc_div(b, a):
    q = abs(b) // abs(a)
    return -q if (a < 0) != (b < 0) else q


@dataclass(frozen=True)
class OpInfo:
    pops: int
    grows: bool = False
    operand: bool = False


OPS = {
    "push": OpInfo(0, grows=True, operand=True),
    "pop": OpInfo(1),
    "dup": OpInfo(1, grows=True),
    "swap": OpInfo(2),
    "over": OpInfo(2, grows=True),
    "rot": OpInfo(3),
    "add": OpInfo(2),
    "sub": OpInfo(2),
    "mul": OpInfo(2),
    "div": OpInfo(2),
    "mod": OpInfo(2),
    "neg": OpInfo(1),
    "and": OpInfo(2),
    "or": OpInfo(2),
    "xor": OpInfo(2),
    "not": OpInfo(1),
    "shl": OpInfo(2),
    "shr": OpInfo(2),
    "sar": OpInfo(2),
    "eq": OpInfo(2),
    "ne": OpInfo(2),
    "lt": OpInfo(2),
    "le": OpInfo(2),
    "ltu": OpInfo(2),
    "divu": OpInfo(2),
    "modu": OpInfo(2),
    "addv": OpInfo(2),
    "subv": OpInfo(2),
    "mulv": OpInfo(2),
    "jmp": OpInfo(0, operand=True),
    "jz": OpInfo(1, operand=True),
    "jnz": OpInfo(1, operand=True),
    "call": OpInfo(0, operand=True),
    "ret": OpInfo(0),
    "load": OpInfo(1),
    "store": OpInfo(2),
    "ld": OpInfo(0, grows=True, operand=True),
    "st": OpInfo(1, operand=True),
    "print": OpInfo(1),
    "printx": OpInfo(1),
    "printu": OpInfo(1),
    "halt": OpInfo(0),
}

JUMPS = {"jmp", "jz", "jnz", "call"}
DIVISIONS = {"div", "mod", "divu", "modu"}
CHECKED = {"addv": lambda b, a: b + a, "subv": lambda b, a: b - a, "mulv": lambda b, a: b * a}


class AsmError(Exception):
    def __init__(self, line, message):
        super().__init__(message)
        self.line = line
        self.message = message


class VmError(Exception):
    pass


@dataclass
class Operand:
    """A literal value, or a name resolved once every line has been read."""
    value: int = 0
    name: str | None = None
    line: int = 0


@dataclass
class Instr:
    op: str
    arg: Operand | None
    line: int


@dataclass
class DataBlock:
    addr: int
    values: list
    line: int


@dataclass
class Program:
    code: list = field(default_factory=list)
    data: list = field(default_factory=list)
    names: dict = field(default_factory=dict)


def parse_literal(text, line):
    """Returns the value of a numeric or character literal, or None if the
    text is not a literal at all."""
    if DEC_RE.match(text):
        value = int(text)
        if not WORD_MIN <= value <= WORD_MAX:
            raise AsmError(line, "operand out of range")
        return value
    if HEX_RE.match(text):
        value = int(text[2:], 16)
        if value > WORD_MASK:
            raise AsmError(line, "operand out of range")
        return wrap(value)
    if len(text) == 3 and text[0] == "'" and text[2] == "'":
        return ord(text[1])
    return None


def parse_operand(text, line):
    value = parse_literal(text, line)
    if value is not None:
        return Operand(value=value, line=line)
    if NAME_RE.match(text):
        return Operand(name=text, line=line)
    raise AsmError(line, f"bad operand {text}")


class Assembler:
    def __init__(self):
        self.program = Program()

    def define(self, name, value, line):
        if name in self.program.names:
            raise AsmError(line, f"duplicate name {name}")
        self.program.names[name] = value

    def directive(self, tokens, line):
        kind = tokens[0]
        if kind == ".const":
            if len(tokens) < 3:
                raise AsmError(line, "missing operand")
            if len(tokens) > 3:
                raise AsmError(line, "too many operands")
            if not NAME_RE.match(tokens[1]):
                raise AsmError(line, f"bad name {tokens[1]}")
            value = parse_literal(tokens[2], line)
            if value is None:
                raise AsmError(line, f"bad operand {tokens[2]}")
            self.define(tokens[1], value, line)
        elif kind == ".data":
            if len(tokens) < 3:
                raise AsmError(line, "missing operand")
            if not DEC_RE.match(tokens[1]) or not 0 <= int(tokens[1]) < MEMORY_SIZE:
                raise AsmError(line, "bad address")
            addr = int(tokens[1])
            values = [parse_operand(t, line) for t in tokens[2:]]
            if addr + len(values) > MEMORY_SIZE:
                raise AsmError(line, "data out of range")
            self.program.data.append(DataBlock(addr, values, line))
        else:
            raise AsmError(line, f"unknown directive {kind}")

    def statement(self, tokens, line):
        op = tokens[0]
        info = OPS.get(op)
        if info is None:
            raise AsmError(line, f"unknown instruction {op}")
        if len(tokens) > 2:
            raise AsmError(line, "too many operands")
        if info.operand and len(tokens) < 2:
            raise AsmError(line, "missing operand")
        if not info.operand and len(tokens) > 1:
            raise AsmError(line, "unexpected operand")
        arg = parse_operand(tokens[1], line) if info.operand else None
        self.program.code.append(Instr(op, arg, line))

    def line(self, text, line):
        tokens = text.split(";", 1)[0].split()
        if tokens and tokens[0].endswith(":"):
            label = tokens[0][:-1]
            if not NAME_RE.match(label):
                raise AsmError(line, f"bad label {tokens[0]}")
            self.define(label, len(self.program.code), line)
            tokens = tokens[1:]
        if not tokens:
            return
        if tokens[0].startswith("."):
            self.directive(tokens, line)
        else:
            self.statement(tokens, line)

    def resolve(self, operand):
        if operand.name is None:
            return
        if operand.name not in self.program.names:
            raise AsmError(operand.line, f"undefined name {operand.name}")
        operand.value = self.program.names[operand.name]
        operand.name = None

    def assemble(self, source):
        for number, text in enumerate(source.split("\n"), 1):
            self.line(text, number)
        pending = [ins.arg for ins in self.program.code if ins.arg is not None]
        pending += [v for block in self.program.data for v in block.values]
        pending.sort(key=lambda o: o.line)
        for operand in pending:
            self.resolve(operand)
        return self.program


class Machine:
    def __init__(self, program):
        self.code = program.code
        self.memory = [0] * MEMORY_SIZE
        for block in program.data:
            for i, v in enumerate(block.values):
                self.memory[block.addr + i] = v.value
        self.stack = []
        self.calls = []
        self.pc = 0
        self.steps = 0
        self.output = []

    def check(self, ins):
        """Raises the error the instruction would fail with, before it changes anything."""
        info = OPS[ins.op]
        st = self.stack
        if self.steps == STEP_LIMIT:
            raise VmError("step limit exceeded")
        if len(st) < info.pops:
            raise VmError("stack underflow")
        if ins.op in DIVISIONS and st[-1] == 0:
            raise VmError("division by zero")
        if ins.op in ("load", "store") and not 0 <= st[-1] < MEMORY_SIZE:
            raise VmError("bad address")
        if ins.op in ("ld", "st") and not 0 <= ins.arg.value < MEMORY_SIZE:
            raise VmError("bad address")
        if info.grows and len(st) == STACK_LIMIT:
            raise VmError("stack overflow")
        if ins.op in JUMPS and self.takes_jump(ins) and not 0 <= ins.arg.value <= len(self.code):
            raise VmError("bad jump")
        if ins.op == "call" and len(self.calls) == CALL_LIMIT:
            raise VmError("call stack overflow")
        if ins.op == "ret" and not self.calls:
            raise VmError("return without call")
        if ins.op in CHECKED and not WORD_MIN <= CHECKED[ins.op](st[-2], st[-1]) <= WORD_MAX:
            raise VmError("overflow")

    def takes_jump(self, ins):
        if ins.op == "jz":
            return self.stack[-1] == 0
        if ins.op == "jnz":
            return self.stack[-1] != 0
        return True

    def binary(self, op, b, a):
        if op == "add":
            return wrap(b + a)
        if op == "sub":
            return wrap(b - a)
        if op == "mul":
            return wrap(b * a)
        if op == "div":
            return wrap(trunc_div(b, a))
        if op == "mod":
            return wrap(b - trunc_div(b, a) * a)
        if op == "divu":
            return wrap(to_unsigned(b) // to_unsigned(a))
        if op == "modu":
            return wrap(to_unsigned(b) % to_unsigned(a))
        if op in CHECKED:
            return CHECKED[op](b, a)
        if op == "and":
            return b & a
        if op == "or":
            return b | a
        if op == "xor":
            return b ^ a
        shift = a & (WORD_BITS - 1)
        if op == "shl":
            return wrap(b << shift)
        if op == "shr":
            return wrap(to_unsigned(b) >> shift)
        if op == "sar":
            return b >> shift
        if op == "eq":
            return int(b == a)
        if op == "ne":
            return int(b != a)
        if op == "lt":
            return int(b < a)
        if op == "le":
            return int(b <= a)
        if op == "ltu":
            return int(to_unsigned(b) < to_unsigned(a))
        raise AssertionError(op)

    def execute(self, ins):
        st = self.stack
        op = ins.op
        info = OPS[op]
        if info.pops == 2 and not info.operand and op not in ("swap", "over", "store"):
            a = st.pop()
            b = st.pop()
            st.append(self.binary(op, b, a))
            return
        if op == "push":
            st.append(ins.arg.value)
        elif op == "pop":
            st.pop()
        elif op == "dup":
            st.append(st[-1])
        elif op == "swap":
            st[-1], st[-2] = st[-2], st[-1]
        elif op == "over":
            st.append(st[-2])
        elif op == "rot":
            st.append(st.pop(-3))
        elif op == "neg":
            st[-1] = wrap(-st[-1])
        elif op == "not":
            st[-1] = ~st[-1]
        elif op == "jmp":
            self.pc = ins.arg.value
        elif op == "jz":
            if st.pop() == 0:
                self.pc = ins.arg.value
        elif op == "jnz":
            if st.pop() != 0:
                self.pc = ins.arg.value
        elif op == "call":
            self.calls.append(self.pc)
            self.pc = ins.arg.value
        elif op == "ret":
            self.pc = self.calls.pop()
        elif op == "load":
            st[-1] = self.memory[st[-1]]
        elif op == "store":
            addr = st.pop()
            self.memory[addr] = st.pop()
        elif op == "ld":
            st.append(self.memory[ins.arg.value])
        elif op == "st":
            self.memory[ins.arg.value] = st.pop()
        elif op == "print":
            self.output.append(str(st.pop()))
        elif op == "printx":
            self.output.append(format(to_unsigned(st.pop()), f"0{HEX_DIGITS}x"))
        elif op == "printu":
            self.output.append(str(to_unsigned(st.pop())))
        elif op == "halt":
            self.pc = len(self.code)
        else:
            raise AssertionError(op)

    def run(self):
        while self.pc < len(self.code):
            ins = self.code[self.pc]
            try:
                self.check(ins)
            except VmError as err:
                self.output.append(f"error: {err} at {self.pc}")
                return
            self.steps += 1
            self.pc += 1
            self.execute(ins)

    def report(self):
        lines = list(self.output)
        lines.append(f"steps: {self.steps}")
        lines.append(" ".join(["stack:"] + [str(v) for v in self.stack]))
        cells = [f"{addr}:{v}" for addr, v in enumerate(self.memory) if v != 0]
        lines.append(" ".join(["memory:"] + cells))
        return lines


def main():
    source = sys.stdin.read()
    try:
        program = Assembler().assemble(source)
    except AsmError as err:
        print(f"asm error at line {err.line}: {err.message}")
        return
    machine = Machine(program)
    machine.run()
    sys.stdout.write("".join(line + "\n" for line in machine.report()))


if __name__ == "__main__":
    main()
