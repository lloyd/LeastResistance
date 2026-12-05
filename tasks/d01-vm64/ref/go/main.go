package main

import (
	"bufio"
	"fmt"
	"io"
	"math"
	"os"
	"sort"
	"strconv"
	"strings"
)

type Word = int64
type UWord = uint64

const (
	wordBits   = 64
	memorySize = 256
	stackLimit = 256
	callLimit  = 64
	stepLimit  = 100000
)

type Op int

const (
	OpPush Op = iota
	OpPop
	OpDup
	OpSwap
	OpOver
	OpRot
	OpAdd
	OpSub
	OpMul
	OpDiv
	OpMod
	OpNeg
	OpAnd
	OpOr
	OpXor
	OpNot
	OpShl
	OpShr
	OpSar
	OpEq
	OpNe
	OpLt
	OpLe
	OpLtu
	OpDivu
	OpModu
	OpAddv
	OpSubv
	OpMulv
	OpJmp
	OpJz
	OpJnz
	OpCall
	OpRet
	OpLoad
	OpStore
	OpLd
	OpSt
	OpPrint
	OpPrintx
	OpPrintu
	OpHalt
)

type opInfo struct {
	pops    int
	grows   bool
	operand bool
	binary  bool
}

var opNames = map[string]Op{
	"push": OpPush, "pop": OpPop, "dup": OpDup, "swap": OpSwap, "over": OpOver, "rot": OpRot,
	"add": OpAdd, "sub": OpSub, "mul": OpMul, "div": OpDiv, "mod": OpMod, "neg": OpNeg,
	"and": OpAnd, "or": OpOr, "xor": OpXor, "not": OpNot, "shl": OpShl, "shr": OpShr, "sar": OpSar,
	"eq": OpEq, "ne": OpNe, "lt": OpLt, "le": OpLe, "ltu": OpLtu,
	"divu": OpDivu, "modu": OpModu, "addv": OpAddv, "subv": OpSubv, "mulv": OpMulv,
	"jmp": OpJmp, "jz": OpJz, "jnz": OpJnz, "call": OpCall, "ret": OpRet,
	"load": OpLoad, "store": OpStore, "ld": OpLd, "st": OpSt,
	"print": OpPrint, "printx": OpPrintx, "printu": OpPrintu, "halt": OpHalt,
}

var ops = map[Op]opInfo{
	OpPush:   {pops: 0, grows: true, operand: true},
	OpPop:    {pops: 1},
	OpDup:    {pops: 1, grows: true},
	OpSwap:   {pops: 2},
	OpOver:   {pops: 2, grows: true},
	OpRot:    {pops: 3},
	OpAdd:    {pops: 2, binary: true},
	OpSub:    {pops: 2, binary: true},
	OpMul:    {pops: 2, binary: true},
	OpDiv:    {pops: 2, binary: true},
	OpMod:    {pops: 2, binary: true},
	OpNeg:    {pops: 1},
	OpAnd:    {pops: 2, binary: true},
	OpOr:     {pops: 2, binary: true},
	OpXor:    {pops: 2, binary: true},
	OpNot:    {pops: 1},
	OpShl:    {pops: 2, binary: true},
	OpShr:    {pops: 2, binary: true},
	OpSar:    {pops: 2, binary: true},
	OpEq:     {pops: 2, binary: true},
	OpNe:     {pops: 2, binary: true},
	OpLt:     {pops: 2, binary: true},
	OpLe:     {pops: 2, binary: true},
	OpLtu:    {pops: 2, binary: true},
	OpDivu:   {pops: 2, binary: true},
	OpModu:   {pops: 2, binary: true},
	OpAddv:   {pops: 2, binary: true},
	OpSubv:   {pops: 2, binary: true},
	OpMulv:   {pops: 2, binary: true},
	OpJmp:    {operand: true},
	OpJz:     {pops: 1, operand: true},
	OpJnz:    {pops: 1, operand: true},
	OpCall:   {operand: true},
	OpRet:    {},
	OpLoad:   {pops: 1},
	OpStore:  {pops: 2},
	OpLd:     {grows: true, operand: true},
	OpSt:     {pops: 1, operand: true},
	OpPrint:  {pops: 1},
	OpPrintx: {pops: 1},
	OpPrintu: {pops: 1},
	OpHalt:   {},
}

type AsmError struct {
	Line int
	Msg  string
}

func (e *AsmError) Error() string {
	return fmt.Sprintf("asm error at line %d: %s", e.Line, e.Msg)
}

func asmErr(line int, format string, args ...any) error {
	return &AsmError{Line: line, Msg: fmt.Sprintf(format, args...)}
}

// operand holds a value at once, or a name resolved after every line is read.
type operand struct {
	value Word
	name  string
	line  int
}

type instr struct {
	op  Op
	arg *operand
}

type dataBlock struct {
	addr   int
	values []*operand
}

type assembler struct {
	code  []instr
	data  []dataBlock
	names map[string]Word
}

func isName(s string) bool {
	if s == "" {
		return false
	}
	for i, c := range s {
		letter := c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
		if !letter && (i == 0 || c < '0' || c > '9') {
			return false
		}
	}
	return true
}

func isDecimal(s string) bool {
	digits := strings.TrimPrefix(s, "-")
	if digits == "" {
		return false
	}
	for _, c := range digits {
		if c < '0' || c > '9' {
			return false
		}
	}
	return true
}

func isHex(s string) bool {
	digits, ok := strings.CutPrefix(s, "0x")
	if !ok || digits == "" {
		return false
	}
	for _, c := range digits {
		if !strings.ContainsRune("0123456789abcdefABCDEF", c) {
			return false
		}
	}
	return true
}

// parseLiteral reports ok=false when the text is not a literal at all.
func parseLiteral(text string, line int) (Word, bool, error) {
	switch {
	case isDecimal(text):
		v, err := strconv.ParseInt(text, 10, wordBits)
		if err != nil {
			return 0, true, asmErr(line, "operand out of range")
		}
		return Word(v), true, nil
	case isHex(text):
		v, err := strconv.ParseUint(text[2:], 16, wordBits)
		if err != nil {
			return 0, true, asmErr(line, "operand out of range")
		}
		return Word(UWord(v)), true, nil
	case len(text) == 3 && text[0] == '\'' && text[2] == '\'':
		return Word(text[1]), true, nil
	}
	return 0, false, nil
}

func parseOperand(text string, line int) (*operand, error) {
	v, ok, err := parseLiteral(text, line)
	if err != nil {
		return nil, err
	}
	if ok {
		return &operand{value: v, line: line}, nil
	}
	if isName(text) {
		return &operand{name: text, line: line}, nil
	}
	return nil, asmErr(line, "bad operand %s", text)
}

func (a *assembler) define(name string, value Word, line int) error {
	if _, dup := a.names[name]; dup {
		return asmErr(line, "duplicate name %s", name)
	}
	a.names[name] = value
	return nil
}

func (a *assembler) directive(tokens []string, line int) error {
	switch tokens[0] {
	case ".const":
		if len(tokens) < 3 {
			return asmErr(line, "missing operand")
		}
		if len(tokens) > 3 {
			return asmErr(line, "too many operands")
		}
		if !isName(tokens[1]) {
			return asmErr(line, "bad name %s", tokens[1])
		}
		v, ok, err := parseLiteral(tokens[2], line)
		if err != nil {
			return err
		}
		if !ok {
			return asmErr(line, "bad operand %s", tokens[2])
		}
		return a.define(tokens[1], v, line)
	case ".data":
		if len(tokens) < 3 {
			return asmErr(line, "missing operand")
		}
		addr, err := strconv.Atoi(tokens[1])
		if err != nil || !isDecimal(tokens[1]) || addr < 0 || addr >= memorySize {
			return asmErr(line, "bad address")
		}
		block := dataBlock{addr: addr}
		for _, t := range tokens[2:] {
			o, err := parseOperand(t, line)
			if err != nil {
				return err
			}
			block.values = append(block.values, o)
		}
		if addr+len(block.values) > memorySize {
			return asmErr(line, "data out of range")
		}
		a.data = append(a.data, block)
		return nil
	}
	return asmErr(line, "unknown directive %s", tokens[0])
}

func (a *assembler) statement(tokens []string, line int) error {
	op, known := opNames[tokens[0]]
	if !known {
		return asmErr(line, "unknown instruction %s", tokens[0])
	}
	if len(tokens) > 2 {
		return asmErr(line, "too many operands")
	}
	info := ops[op]
	if info.operand && len(tokens) < 2 {
		return asmErr(line, "missing operand")
	}
	if !info.operand && len(tokens) > 1 {
		return asmErr(line, "unexpected operand")
	}
	ins := instr{op: op}
	if info.operand {
		o, err := parseOperand(tokens[1], line)
		if err != nil {
			return err
		}
		ins.arg = o
	}
	a.code = append(a.code, ins)
	return nil
}

func (a *assembler) line(text string, line int) error {
	if i := strings.IndexByte(text, ';'); i >= 0 {
		text = text[:i]
	}
	tokens := strings.Fields(text)
	if len(tokens) > 0 && strings.HasSuffix(tokens[0], ":") {
		label := strings.TrimSuffix(tokens[0], ":")
		if !isName(label) {
			return asmErr(line, "bad label %s", tokens[0])
		}
		if err := a.define(label, Word(len(a.code)), line); err != nil {
			return err
		}
		tokens = tokens[1:]
	}
	switch {
	case len(tokens) == 0:
		return nil
	case strings.HasPrefix(tokens[0], "."):
		return a.directive(tokens, line)
	default:
		return a.statement(tokens, line)
	}
}

func assemble(source string) (*machine, error) {
	a := &assembler{names: map[string]Word{}}
	for i, text := range strings.Split(source, "\n") {
		if err := a.line(text, i+1); err != nil {
			return nil, err
		}
	}
	var pending []*operand
	for _, ins := range a.code {
		if ins.arg != nil {
			pending = append(pending, ins.arg)
		}
	}
	for _, b := range a.data {
		pending = append(pending, b.values...)
	}
	sort.SliceStable(pending, func(i, j int) bool { return pending[i].line < pending[j].line })
	for _, o := range pending {
		if o.name == "" {
			continue
		}
		v, ok := a.names[o.name]
		if !ok {
			return nil, asmErr(o.line, "undefined name %s", o.name)
		}
		o.value = v
	}
	m := &machine{memory: make([]Word, memorySize)}
	for _, ins := range a.code {
		var v Word
		if ins.arg != nil {
			v = ins.arg.value
		}
		m.code = append(m.code, code{ins.op, v})
	}
	for _, b := range a.data {
		for i, o := range b.values {
			m.memory[b.addr+i] = o.value
		}
	}
	return m, nil
}

type code struct {
	op  Op
	arg Word
}

type machine struct {
	code   []code
	memory []Word
	stack  []Word
	calls  []int
	pc     int
	steps  int
	output []string
}

type vmError string

func (e vmError) Error() string { return string(e) }

const (
	errStepLimit     vmError = "step limit exceeded"
	errUnderflow     vmError = "stack underflow"
	errDivZero       vmError = "division by zero"
	errBadAddress    vmError = "bad address"
	errOverflow      vmError = "stack overflow"
	errBadJump       vmError = "bad jump"
	errCallOverflow  vmError = "call stack overflow"
	errReturnNoCall  vmError = "return without call"
	errArithOverflow vmError = "overflow"
)

func validAddress(v Word) bool { return v >= 0 && v < memorySize }

func (m *machine) top() Word { return m.stack[len(m.stack)-1] }

func (m *machine) jumps(c code) bool {
	switch c.op {
	case OpJmp, OpCall:
		return true
	case OpJz:
		return m.top() == 0
	case OpJnz:
		return m.top() != 0
	}
	return false
}

// check returns the error an instruction would fail with, before it changes anything.
func (m *machine) check(c code) error {
	info := ops[c.op]
	switch {
	case m.steps == stepLimit:
		return errStepLimit
	case len(m.stack) < info.pops:
		return errUnderflow
	case (c.op == OpDiv || c.op == OpMod || c.op == OpDivu || c.op == OpModu) && m.top() == 0:
		return errDivZero
	case (c.op == OpLoad || c.op == OpStore) && !validAddress(m.top()),
		(c.op == OpLd || c.op == OpSt) && !validAddress(c.arg):
		return errBadAddress
	case info.grows && len(m.stack) == stackLimit:
		return errOverflow
	case m.jumps(c) && (c.arg < 0 || int(c.arg) > len(m.code)):
		return errBadJump
	case c.op == OpCall && len(m.calls) == callLimit:
		return errCallOverflow
	case c.op == OpRet && len(m.calls) == 0:
		return errReturnNoCall
	case isChecked(c.op):
		if _, ok := checked(c.op, m.stack[len(m.stack)-2], m.top()); !ok {
			return errArithOverflow
		}
	}
	return nil
}

func isChecked(op Op) bool { return op == OpAddv || op == OpSubv || op == OpMulv }

// checked computes b op a and reports whether the exact result fits a word;
// Go wraps silently, so the overflow has to be read off the operands.
func checked(op Op, b, a Word) (Word, bool) {
	switch op {
	case OpAddv:
		r := b + a
		return r, (a >= 0) == (r >= b)
	case OpSubv:
		r := b - a
		return r, (a >= 0) == (r <= b)
	case OpMulv:
		if a == 0 || b == 0 {
			return 0, true
		}
		if (a == -1 && b == math.MinInt64) || (b == -1 && a == math.MinInt64) {
			return 0, false
		}
		r := b * a
		return r, r/a == b
	}
	panic(fmt.Sprintf("not a checked instruction: %d", op))
}

func boolWord(b bool) Word {
	if b {
		return 1
	}
	return 0
}

func binary(op Op, b, a Word) Word {
	shift := UWord(a) & (wordBits - 1)
	switch op {
	case OpAdd:
		return b + a
	case OpSub:
		return b - a
	case OpMul:
		return b * a
	case OpDiv:
		// Go's division already wraps the most negative word divided by -1.
		return b / a
	case OpMod:
		return b % a
	case OpAnd:
		return b & a
	case OpOr:
		return b | a
	case OpXor:
		return b ^ a
	case OpShl:
		return b << shift
	case OpShr:
		return Word(UWord(b) >> shift)
	case OpSar:
		return b >> shift
	case OpEq:
		return boolWord(b == a)
	case OpNe:
		return boolWord(b != a)
	case OpLt:
		return boolWord(b < a)
	case OpLe:
		return boolWord(b <= a)
	case OpLtu:
		return boolWord(UWord(b) < UWord(a))
	case OpDivu:
		return Word(UWord(b) / UWord(a))
	case OpModu:
		return Word(UWord(b) % UWord(a))
	case OpAddv, OpSubv, OpMulv:
		r, _ := checked(op, b, a)
		return r
	}
	panic(fmt.Sprintf("not a binary instruction: %d", op))
}

func (m *machine) pop() Word {
	v := m.top()
	m.stack = m.stack[:len(m.stack)-1]
	return v
}

func (m *machine) push(v Word) { m.stack = append(m.stack, v) }

func (m *machine) execute(c code) {
	if ops[c.op].binary {
		a := m.pop()
		b := m.pop()
		m.push(binary(c.op, b, a))
		return
	}
	n := len(m.stack)
	switch c.op {
	case OpPush:
		m.push(c.arg)
	case OpPop:
		m.pop()
	case OpDup:
		m.push(m.top())
	case OpSwap:
		m.stack[n-1], m.stack[n-2] = m.stack[n-2], m.stack[n-1]
	case OpOver:
		m.push(m.stack[n-2])
	case OpRot:
		m.stack[n-3], m.stack[n-2], m.stack[n-1] = m.stack[n-2], m.stack[n-1], m.stack[n-3]
	case OpNeg:
		m.stack[n-1] = -m.stack[n-1]
	case OpNot:
		m.stack[n-1] = ^m.stack[n-1]
	case OpJmp:
		m.pc = int(c.arg)
	case OpJz:
		if m.pop() == 0 {
			m.pc = int(c.arg)
		}
	case OpJnz:
		if m.pop() != 0 {
			m.pc = int(c.arg)
		}
	case OpCall:
		m.calls = append(m.calls, m.pc)
		m.pc = int(c.arg)
	case OpRet:
		m.pc = m.calls[len(m.calls)-1]
		m.calls = m.calls[:len(m.calls)-1]
	case OpLoad:
		m.stack[n-1] = m.memory[m.stack[n-1]]
	case OpStore:
		addr := m.pop()
		m.memory[addr] = m.pop()
	case OpLd:
		m.push(m.memory[c.arg])
	case OpSt:
		m.memory[c.arg] = m.pop()
	case OpPrint:
		m.output = append(m.output, strconv.FormatInt(int64(m.pop()), 10))
	case OpPrintx:
		m.output = append(m.output, fmt.Sprintf("%0*x", wordBits/4, UWord(m.pop())))
	case OpPrintu:
		m.output = append(m.output, strconv.FormatUint(UWord(m.pop()), 10))
	case OpHalt:
		m.pc = len(m.code)
	default:
		panic(fmt.Sprintf("unhandled instruction %d", c.op))
	}
}

func (m *machine) run() {
	for m.pc < len(m.code) {
		c := m.code[m.pc]
		if err := m.check(c); err != nil {
			m.output = append(m.output, fmt.Sprintf("error: %v at %d", err, m.pc))
			return
		}
		m.steps++
		m.pc++
		m.execute(c)
	}
}

func (m *machine) report(w *bufio.Writer) {
	for _, line := range m.output {
		fmt.Fprintln(w, line)
	}
	fmt.Fprintf(w, "steps: %d\nstack:", m.steps)
	for _, v := range m.stack {
		fmt.Fprintf(w, " %d", v)
	}
	fmt.Fprint(w, "\nmemory:")
	for addr, v := range m.memory {
		if v != 0 {
			fmt.Fprintf(w, " %d:%d", addr, v)
		}
	}
	fmt.Fprintln(w)
}

func main() {
	source, err := io.ReadAll(os.Stdin)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	m, err := assemble(string(source))
	if err != nil {
		fmt.Fprintln(w, err)
		return
	}
	m.run()
	m.report(w)
}
