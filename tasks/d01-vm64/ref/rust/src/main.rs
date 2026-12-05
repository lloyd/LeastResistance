use std::collections::HashMap;
use std::fmt;
use std::io::{self, Read, Write};

type Word = i64;
type UWord = u64;

const WORD_BITS: u32 = Word::BITS;
const MEMORY_SIZE: usize = 256;
const STACK_LIMIT: usize = 256;
const CALL_LIMIT: usize = 64;
const STEP_LIMIT: u64 = 100_000;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Op {
    Push,
    Pop,
    Dup,
    Swap,
    Over,
    Rot,
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Neg,
    And,
    Or,
    Xor,
    Not,
    Shl,
    Shr,
    Sar,
    Eq,
    Ne,
    Lt,
    Le,
    Ltu,
    Divu,
    Modu,
    Addv,
    Subv,
    Mulv,
    Jmp,
    Jz,
    Jnz,
    Call,
    Ret,
    Load,
    Store,
    Ld,
    St,
    Print,
    Printx,
    Printu,
    Halt,
}

const OPS: &[(&str, Op)] = &[
    ("push", Op::Push),
    ("pop", Op::Pop),
    ("dup", Op::Dup),
    ("swap", Op::Swap),
    ("over", Op::Over),
    ("rot", Op::Rot),
    ("add", Op::Add),
    ("sub", Op::Sub),
    ("mul", Op::Mul),
    ("div", Op::Div),
    ("mod", Op::Mod),
    ("neg", Op::Neg),
    ("and", Op::And),
    ("or", Op::Or),
    ("xor", Op::Xor),
    ("not", Op::Not),
    ("shl", Op::Shl),
    ("shr", Op::Shr),
    ("sar", Op::Sar),
    ("eq", Op::Eq),
    ("ne", Op::Ne),
    ("lt", Op::Lt),
    ("le", Op::Le),
    ("ltu", Op::Ltu),
    ("divu", Op::Divu),
    ("modu", Op::Modu),
    ("addv", Op::Addv),
    ("subv", Op::Subv),
    ("mulv", Op::Mulv),
    ("jmp", Op::Jmp),
    ("jz", Op::Jz),
    ("jnz", Op::Jnz),
    ("call", Op::Call),
    ("ret", Op::Ret),
    ("load", Op::Load),
    ("store", Op::Store),
    ("ld", Op::Ld),
    ("st", Op::St),
    ("print", Op::Print),
    ("printx", Op::Printx),
    ("printu", Op::Printu),
    ("halt", Op::Halt),
];

impl Op {
    fn lookup(name: &str) -> Option<Op> {
        OPS.iter().find(|(n, _)| *n == name).map(|&(_, op)| op)
    }

    fn pops(self) -> usize {
        use Op::*;
        match self {
            Push | Jmp | Call | Ret | Ld | Halt => 0,
            Pop | Dup | Neg | Not | Jz | Jnz | Load | St | Print | Printx | Printu => 1,
            Rot => 3,
            _ => 2,
        }
    }

    fn grows(self) -> bool {
        matches!(self, Op::Push | Op::Dup | Op::Over | Op::Ld)
    }

    fn has_operand(self) -> bool {
        matches!(self, Op::Push | Op::Jmp | Op::Jz | Op::Jnz | Op::Call | Op::Ld | Op::St)
    }

    fn is_binary(self) -> bool {
        use Op::*;
        matches!(
            self,
            Add | Sub | Mul | Div | Mod | And | Or | Xor | Shl | Shr | Sar | Eq | Ne | Lt | Le | Ltu
                | Divu | Modu | Addv | Subv | Mulv
        )
    }
}

#[derive(Debug)]
struct AsmError {
    line: usize,
    message: String,
}

impl AsmError {
    fn new(line: usize, message: impl Into<String>) -> Self {
        AsmError { line, message: message.into() }
    }
}

impl fmt::Display for AsmError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "asm error at line {}: {}", self.line, self.message)
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum VmError {
    StepLimit,
    StackUnderflow,
    DivisionByZero,
    BadAddress,
    StackOverflow,
    BadJump,
    CallStackOverflow,
    ReturnWithoutCall,
    Overflow,
}

impl fmt::Display for VmError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let text = match self {
            VmError::StepLimit => "step limit exceeded",
            VmError::StackUnderflow => "stack underflow",
            VmError::DivisionByZero => "division by zero",
            VmError::BadAddress => "bad address",
            VmError::StackOverflow => "stack overflow",
            VmError::BadJump => "bad jump",
            VmError::CallStackOverflow => "call stack overflow",
            VmError::ReturnWithoutCall => "return without call",
            VmError::Overflow => "overflow",
        };
        f.write_str(text)
    }
}

/// An operand is either known at once or names a label or constant that
/// may be defined further down.
#[derive(Clone, Debug)]
enum Operand {
    Value(Word),
    Name(String, usize),
}

#[derive(Clone, Debug)]
struct Instr {
    op: Op,
    arg: Option<Operand>,
}

struct DataBlock {
    addr: usize,
    values: Vec<Operand>,
}

struct Program {
    code: Vec<(Op, Word)>,
    memory: Vec<Word>,
}

fn is_name(s: &str) -> bool {
    let mut chars = s.chars();
    match chars.next() {
        Some(c) if c.is_ascii_alphabetic() || c == '_' => {}
        _ => return false,
    }
    chars.all(|c| c.is_ascii_alphanumeric() || c == '_')
}

fn is_decimal(s: &str) -> bool {
    let digits = s.strip_prefix('-').unwrap_or(s);
    !digits.is_empty() && digits.bytes().all(|b| b.is_ascii_digit())
}

/// Ok(None) means the text is not a literal at all.
fn parse_literal(text: &str, line: usize) -> Result<Option<Word>, AsmError> {
    if is_decimal(text) {
        return text
            .parse::<Word>()
            .map(Some)
            .map_err(|_| AsmError::new(line, "operand out of range"));
    }
    if let Some(hex) = text.strip_prefix("0x") {
        if !hex.is_empty() && hex.bytes().all(|b| b.is_ascii_hexdigit()) {
            let digits = hex.trim_start_matches('0');
            if digits.len() > (WORD_BITS / 4) as usize {
                return Err(AsmError::new(line, "operand out of range"));
            }
            let bits = UWord::from_str_radix(if digits.is_empty() { "0" } else { digits }, 16)
                .map_err(|_| AsmError::new(line, "operand out of range"))?;
            return Ok(Some(bits as Word));
        }
    }
    let bytes = text.as_bytes();
    if bytes.len() == 3 && bytes[0] == b'\'' && bytes[2] == b'\'' {
        return Ok(Some(Word::from(bytes[1])));
    }
    Ok(None)
}

fn parse_operand(text: &str, line: usize) -> Result<Operand, AsmError> {
    if let Some(v) = parse_literal(text, line)? {
        return Ok(Operand::Value(v));
    }
    if is_name(text) {
        return Ok(Operand::Name(text.to_string(), line));
    }
    Err(AsmError::new(line, format!("bad operand {}", text)))
}

#[derive(Default)]
struct Assembler {
    code: Vec<Instr>,
    data: Vec<DataBlock>,
    names: HashMap<String, Word>,
}

impl Assembler {
    fn define(&mut self, name: &str, value: Word, line: usize) -> Result<(), AsmError> {
        if self.names.contains_key(name) {
            return Err(AsmError::new(line, format!("duplicate name {}", name)));
        }
        self.names.insert(name.to_string(), value);
        Ok(())
    }

    fn directive(&mut self, tokens: &[&str], line: usize) -> Result<(), AsmError> {
        match tokens[0] {
            ".const" => {
                if tokens.len() < 3 {
                    return Err(AsmError::new(line, "missing operand"));
                }
                if tokens.len() > 3 {
                    return Err(AsmError::new(line, "too many operands"));
                }
                if !is_name(tokens[1]) {
                    return Err(AsmError::new(line, format!("bad name {}", tokens[1])));
                }
                let value = parse_literal(tokens[2], line)?
                    .ok_or_else(|| AsmError::new(line, format!("bad operand {}", tokens[2])))?;
                self.define(tokens[1], value, line)
            }
            ".data" => {
                if tokens.len() < 3 {
                    return Err(AsmError::new(line, "missing operand"));
                }
                let addr = match tokens[1].parse::<i64>() {
                    Ok(a) if is_decimal(tokens[1]) && (0..MEMORY_SIZE as i64).contains(&a) => a as usize,
                    _ => return Err(AsmError::new(line, "bad address")),
                };
                let values = tokens[2..]
                    .iter()
                    .map(|t| parse_operand(t, line))
                    .collect::<Result<Vec<_>, _>>()?;
                if addr + values.len() > MEMORY_SIZE {
                    return Err(AsmError::new(line, "data out of range"));
                }
                self.data.push(DataBlock { addr, values });
                Ok(())
            }
            other => Err(AsmError::new(line, format!("unknown directive {}", other))),
        }
    }

    fn statement(&mut self, tokens: &[&str], line: usize) -> Result<(), AsmError> {
        let op = Op::lookup(tokens[0])
            .ok_or_else(|| AsmError::new(line, format!("unknown instruction {}", tokens[0])))?;
        if tokens.len() > 2 {
            return Err(AsmError::new(line, "too many operands"));
        }
        let arg = match (op.has_operand(), tokens.get(1)) {
            (true, None) => return Err(AsmError::new(line, "missing operand")),
            (false, Some(_)) => return Err(AsmError::new(line, "unexpected operand")),
            (true, Some(t)) => Some(parse_operand(t, line)?),
            (false, None) => None,
        };
        self.code.push(Instr { op, arg });
        Ok(())
    }

    fn line(&mut self, text: &str, line: usize) -> Result<(), AsmError> {
        let text = text.split(';').next().unwrap_or("");
        let mut tokens: Vec<&str> = text.split_whitespace().collect();
        if let Some(first) = tokens.first() {
            if let Some(label) = first.strip_suffix(':') {
                if !is_name(label) {
                    return Err(AsmError::new(line, format!("bad label {}", first)));
                }
                self.define(label, self.code.len() as Word, line)?;
                tokens.remove(0);
            }
        }
        match tokens.first() {
            None => Ok(()),
            Some(t) if t.starts_with('.') => self.directive(&tokens, line),
            Some(_) => self.statement(&tokens, line),
        }
    }

    fn resolve(&self, operand: &Operand) -> Result<Word, AsmError> {
        match operand {
            Operand::Value(v) => Ok(*v),
            Operand::Name(name, line) => self
                .names
                .get(name)
                .copied()
                .ok_or_else(|| AsmError::new(*line, format!("undefined name {}", name))),
        }
    }

    fn assemble(mut self, source: &str) -> Result<Program, AsmError> {
        for (i, text) in source.split('\n').enumerate() {
            self.line(text, i + 1)?;
        }
        let mut pending: Vec<&Operand> = self.code.iter().filter_map(|ins| ins.arg.as_ref()).collect();
        pending.extend(self.data.iter().flat_map(|b| b.values.iter()));
        pending.sort_by_key(|o| match o {
            Operand::Value(_) => 0,
            Operand::Name(_, line) => *line,
        });
        for operand in &pending {
            self.resolve(operand)?;
        }
        let mut code = Vec::with_capacity(self.code.len());
        for ins in &self.code {
            let value = match &ins.arg {
                Some(o) => self.resolve(o)?,
                None => 0,
            };
            code.push((ins.op, value));
        }
        let mut memory = vec![0; MEMORY_SIZE];
        for block in &self.data {
            for (i, v) in block.values.iter().enumerate() {
                memory[block.addr + i] = self.resolve(v)?;
            }
        }
        Ok(Program { code, memory })
    }
}

struct Machine {
    code: Vec<(Op, Word)>,
    memory: Vec<Word>,
    stack: Vec<Word>,
    calls: Vec<usize>,
    pc: usize,
    steps: u64,
    output: Vec<String>,
}

fn address(v: Word) -> Option<usize> {
    usize::try_from(v).ok().filter(|&a| a < MEMORY_SIZE)
}

fn binary(op: Op, b: Word, a: Word) -> Word {
    let shift = (a as u32) & (WORD_BITS - 1);
    match op {
        Op::Add => b.wrapping_add(a),
        Op::Sub => b.wrapping_sub(a),
        Op::Mul => b.wrapping_mul(a),
        Op::Div => b.wrapping_div(a),
        Op::Mod => b.wrapping_rem(a),
        Op::And => b & a,
        Op::Or => b | a,
        Op::Xor => b ^ a,
        Op::Shl => b.wrapping_shl(shift),
        Op::Shr => ((b as UWord) >> shift) as Word,
        Op::Sar => b >> shift,
        Op::Eq => Word::from(b == a),
        Op::Ne => Word::from(b != a),
        Op::Lt => Word::from(b < a),
        Op::Le => Word::from(b <= a),
        Op::Ltu => Word::from((b as UWord) < (a as UWord)),
        Op::Divu => ((b as UWord) / (a as UWord)) as Word,
        Op::Modu => ((b as UWord) % (a as UWord)) as Word,
        Op::Addv | Op::Subv | Op::Mulv => checked(op, b, a).expect("checked before execution"),
        _ => unreachable!("not a binary instruction: {:?}", op),
    }
}

/// The exact result of a checked instruction, or None when it does not fit a word.
fn checked(op: Op, b: Word, a: Word) -> Option<Word> {
    match op {
        Op::Addv => b.checked_add(a),
        Op::Subv => b.checked_sub(a),
        Op::Mulv => b.checked_mul(a),
        _ => unreachable!("not a checked instruction: {:?}", op),
    }
}

impl Machine {
    fn new(program: Program) -> Self {
        Machine {
            code: program.code,
            memory: program.memory,
            stack: Vec::new(),
            calls: Vec::new(),
            pc: 0,
            steps: 0,
            output: Vec::new(),
        }
    }

    fn top(&self) -> Word {
        self.stack[self.stack.len() - 1]
    }

    fn jump_target(&self, op: Op, arg: Word) -> Option<Word> {
        match op {
            Op::Jmp | Op::Call => Some(arg),
            Op::Jz if self.top() == 0 => Some(arg),
            Op::Jnz if self.top() != 0 => Some(arg),
            _ => None,
        }
    }

    /// Finds the error an instruction would fail with before it changes anything.
    fn check(&self, op: Op, arg: Word) -> Result<(), VmError> {
        if self.steps == STEP_LIMIT {
            return Err(VmError::StepLimit);
        }
        if self.stack.len() < op.pops() {
            return Err(VmError::StackUnderflow);
        }
        if matches!(op, Op::Div | Op::Mod | Op::Divu | Op::Modu) && self.top() == 0 {
            return Err(VmError::DivisionByZero);
        }
        let bad_address = match op {
            Op::Load | Op::Store => address(self.top()).is_none(),
            Op::Ld | Op::St => address(arg).is_none(),
            _ => false,
        };
        if bad_address {
            return Err(VmError::BadAddress);
        }
        if op.grows() && self.stack.len() == STACK_LIMIT {
            return Err(VmError::StackOverflow);
        }
        if let Some(target) = self.jump_target(op, arg) {
            if usize::try_from(target).map_or(true, |t| t > self.code.len()) {
                return Err(VmError::BadJump);
            }
        }
        if op == Op::Call && self.calls.len() == CALL_LIMIT {
            return Err(VmError::CallStackOverflow);
        }
        if op == Op::Ret && self.calls.is_empty() {
            return Err(VmError::ReturnWithoutCall);
        }
        if matches!(op, Op::Addv | Op::Subv | Op::Mulv) {
            let n = self.stack.len();
            if checked(op, self.stack[n - 2], self.stack[n - 1]).is_none() {
                return Err(VmError::Overflow);
            }
        }
        Ok(())
    }

    fn pop(&mut self) -> Word {
        self.stack.pop().expect("checked before execution")
    }

    fn execute(&mut self, op: Op, arg: Word) {
        if op.is_binary() {
            let a = self.pop();
            let b = self.pop();
            self.stack.push(binary(op, b, a));
            return;
        }
        let n = self.stack.len();
        match op {
            Op::Push => self.stack.push(arg),
            Op::Pop => {
                self.pop();
            }
            Op::Dup => self.stack.push(self.top()),
            Op::Swap => self.stack.swap(n - 1, n - 2),
            Op::Over => self.stack.push(self.stack[n - 2]),
            Op::Rot => {
                let third = self.stack.remove(n - 3);
                self.stack.push(third);
            }
            Op::Neg => self.stack[n - 1] = self.stack[n - 1].wrapping_neg(),
            Op::Not => self.stack[n - 1] = !self.stack[n - 1],
            Op::Jmp => self.pc = arg as usize,
            Op::Jz => {
                if self.pop() == 0 {
                    self.pc = arg as usize;
                }
            }
            Op::Jnz => {
                if self.pop() != 0 {
                    self.pc = arg as usize;
                }
            }
            Op::Call => {
                self.calls.push(self.pc);
                self.pc = arg as usize;
            }
            Op::Ret => self.pc = self.calls.pop().expect("checked before execution"),
            Op::Load => self.stack[n - 1] = self.memory[self.stack[n - 1] as usize],
            Op::Store => {
                let addr = self.pop() as usize;
                self.memory[addr] = self.pop();
            }
            Op::Ld => self.stack.push(self.memory[arg as usize]),
            Op::St => self.memory[arg as usize] = self.pop(),
            Op::Print => {
                let v = self.pop();
                self.output.push(v.to_string());
            }
            Op::Printx => {
                let v = self.pop() as UWord;
                self.output.push(format!("{:0width$x}", v, width = (WORD_BITS / 4) as usize));
            }
            Op::Printu => {
                let v = self.pop() as UWord;
                self.output.push(v.to_string());
            }
            Op::Halt => self.pc = self.code.len(),
            _ => unreachable!("binary instructions return early"),
        }
    }

    fn run(&mut self) {
        while self.pc < self.code.len() {
            let (op, arg) = self.code[self.pc];
            if let Err(e) = self.check(op, arg) {
                self.output.push(format!("error: {} at {}", e, self.pc));
                return;
            }
            self.steps += 1;
            self.pc += 1;
            self.execute(op, arg);
        }
    }

    fn report(&self, out: &mut impl Write) -> io::Result<()> {
        for line in &self.output {
            writeln!(out, "{}", line)?;
        }
        writeln!(out, "steps: {}", self.steps)?;
        write!(out, "stack:")?;
        for v in &self.stack {
            write!(out, " {}", v)?;
        }
        write!(out, "\nmemory:")?;
        for (addr, v) in self.memory.iter().enumerate().filter(|(_, v)| **v != 0) {
            write!(out, " {}:{}", addr, v)?;
        }
        writeln!(out)
    }
}

fn main() -> io::Result<()> {
    let mut source = String::new();
    io::stdin().read_to_string(&mut source)?;
    let stdout = io::stdout();
    let mut out = io::BufWriter::new(stdout.lock());
    match Assembler::default().assemble(&source) {
        Err(e) => writeln!(out, "{}", e)?,
        Ok(program) => {
            let mut machine = Machine::new(program);
            machine.run();
            machine.report(&mut out)?;
        }
    }
    out.flush()
}
