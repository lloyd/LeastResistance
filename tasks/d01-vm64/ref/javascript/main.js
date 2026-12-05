"use strict";

const fs = require("fs");

const WORD_BITS = 64;
const WORD_MIN = -(2n ** 63n);
const WORD_MAX = 2n ** 63n - 1n;
const UWORD_MAX = 2n ** 64n - 1n;
const MEMORY_SIZE = 256;
const STACK_LIMIT = 256;
const CALL_LIMIT = 64;
const STEP_LIMIT = 100000;

const NAME_RE = /^[A-Za-z_][A-Za-z0-9_]*$/;
const DEC_RE = /^-?[0-9]+$/;
const HEX_RE = /^0x[0-9A-Fa-f]+$/;

// Every value on the stack and in memory is a BigInt holding a 64-bit integer:
// a Number cannot hold one exactly, so asIntN brings each result back in range.
const wrap = (x) => BigInt.asIntN(WORD_BITS, x);
const unsigned = (x) => BigInt.asUintN(WORD_BITS, x);
const bool = (b) => (b ? 1n : 0n);
const fits = (x) => x >= WORD_MIN && x <= WORD_MAX;

const OPS = new Map([
  ["push", { pops: 0, grows: true, operand: true }],
  ["pop", { pops: 1 }],
  ["dup", { pops: 1, grows: true }],
  ["swap", { pops: 2 }],
  ["over", { pops: 2, grows: true }],
  ["rot", { pops: 3 }],
  ["add", { pops: 2, binary: true }],
  ["sub", { pops: 2, binary: true }],
  ["mul", { pops: 2, binary: true }],
  ["div", { pops: 2, binary: true }],
  ["mod", { pops: 2, binary: true }],
  ["neg", { pops: 1 }],
  ["and", { pops: 2, binary: true }],
  ["or", { pops: 2, binary: true }],
  ["xor", { pops: 2, binary: true }],
  ["not", { pops: 1 }],
  ["shl", { pops: 2, binary: true }],
  ["shr", { pops: 2, binary: true }],
  ["sar", { pops: 2, binary: true }],
  ["eq", { pops: 2, binary: true }],
  ["ne", { pops: 2, binary: true }],
  ["lt", { pops: 2, binary: true }],
  ["le", { pops: 2, binary: true }],
  ["ltu", { pops: 2, binary: true }],
  ["divu", { pops: 2, binary: true }],
  ["modu", { pops: 2, binary: true }],
  ["addv", { pops: 2, binary: true }],
  ["subv", { pops: 2, binary: true }],
  ["mulv", { pops: 2, binary: true }],
  ["jmp", { pops: 0, operand: true }],
  ["jz", { pops: 1, operand: true }],
  ["jnz", { pops: 1, operand: true }],
  ["call", { pops: 0, operand: true }],
  ["ret", { pops: 0 }],
  ["load", { pops: 1 }],
  ["store", { pops: 2 }],
  ["ld", { pops: 0, grows: true, operand: true }],
  ["st", { pops: 1, operand: true }],
  ["print", { pops: 1 }],
  ["printx", { pops: 1 }],
  ["printu", { pops: 1 }],
  ["halt", { pops: 0 }],
]);

/** The unwrapped result of a checked instruction; the caller tests whether it fits. */
function exact(op, b, a) {
  if (op === "addv") return b + a;
  if (op === "subv") return b - a;
  return b * a;
}

function binary(op, b, a) {
  const shift = a & BigInt(WORD_BITS - 1);
  switch (op) {
    case "add":
      return wrap(b + a);
    case "sub":
      return wrap(b - a);
    case "mul":
      return wrap(b * a);
    case "div":
      return wrap(b / a);
    case "mod":
      return wrap(b % a);
    case "and":
      return b & a;
    case "or":
      return b | a;
    case "xor":
      return b ^ a;
    case "shl":
      return wrap(b << shift);
    case "shr":
      return wrap(unsigned(b) >> shift);
    case "sar":
      return b >> shift;
    case "eq":
      return bool(b === a);
    case "ne":
      return bool(b !== a);
    case "lt":
      return bool(b < a);
    case "le":
      return bool(b <= a);
    case "ltu":
      return bool(unsigned(b) < unsigned(a));
    case "divu":
      return wrap(unsigned(b) / unsigned(a));
    case "modu":
      return wrap(unsigned(b) % unsigned(a));
    case "addv":
    case "subv":
    case "mulv":
      return exact(op, b, a);
    default:
      throw new Error(`not a binary instruction: ${op}`);
  }
}

const DIVISIONS = new Set(["div", "mod", "divu", "modu"]);
const CHECKED = new Set(["addv", "subv", "mulv"]);
const JUMPS = new Set(["jmp", "jz", "jnz", "call"]);
const STACK_OPS = new Set(["push", "pop", "dup", "swap", "over", "rot", "neg", "not"]);
const CONTROL_OPS = new Set([...JUMPS, "ret", "halt"]);

class AsmError extends Error {
  constructor(line, message) {
    super(message);
    this.line = line;
  }
}

class VmError extends Error {}

function parseDecimal(text, line) {
  const v = BigInt(text);
  if (v < WORD_MIN || v > WORD_MAX) throw new AsmError(line, "operand out of range");
  return v;
}

/** A hex literal is a bit pattern, so its top bit is the sign. */
function parseHex(text, line) {
  const v = BigInt(text);
  if (v > UWORD_MAX) throw new AsmError(line, "operand out of range");
  return wrap(v);
}

function isCharLiteral(text) {
  return text.length === 3 && text[0] === "'" && text[2] === "'";
}

/** Returns the literal's value, or null if the text is not a literal at all. */
function parseLiteral(text, line) {
  if (DEC_RE.test(text)) return parseDecimal(text, line);
  if (HEX_RE.test(text)) return parseHex(text, line);
  if (isCharLiteral(text)) return BigInt(text.charCodeAt(1));
  return null;
}

function parseOperand(text, line) {
  const value = parseLiteral(text, line);
  if (value !== null) return { value, name: null, line };
  if (NAME_RE.test(text)) return { value: 0n, name: text, line };
  throw new AsmError(line, `bad operand ${text}`);
}

class Assembler {
  constructor() {
    this.code = [];
    this.data = [];
    this.names = new Map();
  }

  define(name, value, line) {
    if (this.names.has(name)) throw new AsmError(line, `duplicate name ${name}`);
    this.names.set(name, value);
  }

  directive(tokens, line) {
    const [kind] = tokens;
    if (kind === ".const") {
      if (tokens.length < 3) throw new AsmError(line, "missing operand");
      if (tokens.length > 3) throw new AsmError(line, "too many operands");
      if (!NAME_RE.test(tokens[1])) throw new AsmError(line, `bad name ${tokens[1]}`);
      const value = parseLiteral(tokens[2], line);
      if (value === null) throw new AsmError(line, `bad operand ${tokens[2]}`);
      this.define(tokens[1], value, line);
    } else if (kind === ".data") {
      if (tokens.length < 3) throw new AsmError(line, "missing operand");
      const addr = Number(tokens[1]);
      if (!DEC_RE.test(tokens[1]) || addr < 0 || addr >= MEMORY_SIZE) throw new AsmError(line, "bad address");
      const values = tokens.slice(2).map((t) => parseOperand(t, line));
      if (addr + values.length > MEMORY_SIZE) throw new AsmError(line, "data out of range");
      this.data.push({ addr, values });
    } else {
      throw new AsmError(line, `unknown directive ${kind}`);
    }
  }

  statement(tokens, line) {
    const [op] = tokens;
    const info = OPS.get(op);
    if (!info) throw new AsmError(line, `unknown instruction ${op}`);
    if (tokens.length > 2) throw new AsmError(line, "too many operands");
    if (info.operand && tokens.length < 2) throw new AsmError(line, "missing operand");
    if (!info.operand && tokens.length > 1) throw new AsmError(line, "unexpected operand");
    this.code.push({ op, info, arg: info.operand ? parseOperand(tokens[1], line) : null });
  }

  line(text, line) {
    let tokens = text.split(";", 1)[0].split(/\s+/).filter((t) => t !== "");
    if (tokens.length > 0 && tokens[0].endsWith(":")) {
      const label = tokens[0].slice(0, -1);
      if (!NAME_RE.test(label)) throw new AsmError(line, `bad label ${tokens[0]}`);
      this.define(label, BigInt(this.code.length), line);
      tokens = tokens.slice(1);
    }
    if (tokens.length === 0) return;
    if (tokens[0].startsWith(".")) this.directive(tokens, line);
    else this.statement(tokens, line);
  }

  assemble(source) {
    source.split("\n").forEach((text, i) => this.line(text, i + 1));
    const pending = this.code.filter((ins) => ins.arg).map((ins) => ins.arg);
    for (const block of this.data) pending.push(...block.values);
    pending.sort((x, y) => x.line - y.line);
    for (const operand of pending) {
      if (operand.name === null) continue;
      if (!this.names.has(operand.name)) throw new AsmError(operand.line, `undefined name ${operand.name}`);
      operand.value = this.names.get(operand.name);
    }
    return { code: this.code, data: this.data };
  }
}

class Machine {
  constructor({ code, data }) {
    this.code = code;
    this.memory = new Array(MEMORY_SIZE).fill(0n);
    for (const { addr, values } of data) values.forEach((v, i) => (this.memory[addr + i] = v.value));
    this.stack = [];
    this.calls = [];
    this.pc = 0;
    this.steps = 0;
    this.output = [];
  }

  top() {
    return this.stack[this.stack.length - 1];
  }

  takesJump(op) {
    if (op === "jz") return this.top() === 0n;
    if (op === "jnz") return this.top() !== 0n;
    return JUMPS.has(op);
  }

  /** Throws the error the instruction would fail with, before it changes anything. */
  check({ op, info, arg }) {
    const validAddress = (v) => v >= 0n && v < BigInt(MEMORY_SIZE);
    if (this.steps === STEP_LIMIT) throw new VmError("step limit exceeded");
    if (this.stack.length < info.pops) throw new VmError("stack underflow");
    if (DIVISIONS.has(op) && this.top() === 0n) throw new VmError("division by zero");
    if ((op === "load" || op === "store") && !validAddress(this.top())) throw new VmError("bad address");
    if ((op === "ld" || op === "st") && !validAddress(arg.value)) throw new VmError("bad address");
    if (info.grows && this.stack.length === STACK_LIMIT) throw new VmError("stack overflow");
    if (this.takesJump(op) && (arg.value < 0n || arg.value > BigInt(this.code.length))) throw new VmError("bad jump");
    if (op === "call" && this.calls.length === CALL_LIMIT) throw new VmError("call stack overflow");
    if (op === "ret" && this.calls.length === 0) throw new VmError("return without call");
    if (CHECKED.has(op) && !fits(exact(op, this.stack[this.stack.length - 2], this.top()))) {
      throw new VmError("overflow");
    }
  }

  execute(ins) {
    if (ins.info.binary) {
      const a = this.stack.pop();
      const b = this.stack.pop();
      this.stack.push(binary(ins.op, b, a));
    } else if (STACK_OPS.has(ins.op)) {
      this.stackOp(ins);
    } else if (CONTROL_OPS.has(ins.op)) {
      this.controlOp(ins);
    } else {
      this.memoryOp(ins);
    }
  }

  stackOp({ op, arg }) {
    const st = this.stack;
    const n = st.length;
    switch (op) {
      case "push":
        st.push(arg.value);
        break;
      case "pop":
        st.pop();
        break;
      case "dup":
        st.push(st[n - 1]);
        break;
      case "swap":
        [st[n - 1], st[n - 2]] = [st[n - 2], st[n - 1]];
        break;
      case "over":
        st.push(st[n - 2]);
        break;
      case "rot":
        st.push(...st.splice(n - 3, 1));
        break;
      case "neg":
        st[n - 1] = wrap(-st[n - 1]);
        break;
      case "not":
        st[n - 1] = ~st[n - 1];
        break;
      default:
        throw new Error(`not a stack instruction: ${op}`);
    }
  }

  controlOp({ op, arg }) {
    switch (op) {
      case "jmp":
        this.pc = Number(arg.value);
        break;
      case "jz":
        if (this.stack.pop() === 0n) this.pc = Number(arg.value);
        break;
      case "jnz":
        if (this.stack.pop() !== 0n) this.pc = Number(arg.value);
        break;
      case "call":
        this.calls.push(this.pc);
        this.pc = Number(arg.value);
        break;
      case "ret":
        this.pc = this.calls.pop();
        break;
      case "halt":
        this.pc = this.code.length;
        break;
      default:
        throw new Error(`not a control instruction: ${op}`);
    }
  }

  memoryOp({ op, arg }) {
    const st = this.stack;
    switch (op) {
      case "load":
        st.push(this.memory[Number(st.pop())]);
        break;
      case "store": {
        const addr = Number(st.pop());
        this.memory[addr] = st.pop();
        break;
      }
      case "ld":
        st.push(this.memory[Number(arg.value)]);
        break;
      case "st":
        this.memory[Number(arg.value)] = st.pop();
        break;
      case "print":
        this.output.push(String(st.pop()));
        break;
      case "printx":
        this.output.push(unsigned(st.pop()).toString(16).padStart(WORD_BITS / 4, "0"));
        break;
      case "printu":
        this.output.push(String(unsigned(st.pop())));
        break;
      default:
        throw new Error(`unhandled instruction ${op}`);
    }
  }

  run() {
    while (this.pc < this.code.length) {
      const ins = this.code[this.pc];
      try {
        this.check(ins);
      } catch (err) {
        if (!(err instanceof VmError)) throw err;
        this.output.push(`error: ${err.message} at ${this.pc}`);
        return;
      }
      this.steps++;
      this.pc++;
      this.execute(ins);
    }
  }

  stackLine() {
    return ["stack:", ...this.stack.map(String)].join(" ");
  }

  memoryLine() {
    const cells = [];
    this.memory.forEach((v, addr) => {
      if (v !== 0n) cells.push(`${addr}:${v}`);
    });
    return ["memory:", ...cells].join(" ");
  }

  report() {
    return [...this.output, `steps: ${this.steps}`, this.stackLine(), this.memoryLine()];
  }
}

function main() {
  const source = fs.readFileSync(0, "utf8");
  let program;
  try {
    program = new Assembler().assemble(source);
  } catch (err) {
    if (!(err instanceof AsmError)) throw err;
    process.stdout.write(`asm error at line ${err.line}: ${err.message}\n`);
    return;
  }
  const machine = new Machine(program);
  machine.run();
  process.stdout.write(machine.report().map((l) => l + "\n").join(""));
}

main();
