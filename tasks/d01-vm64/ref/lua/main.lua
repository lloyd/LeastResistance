local WORD_BITS = 64
local HEX_DIGITS = WORD_BITS // 4

local MEMORY_SIZE = 256
local STACK_LIMIT = 256
local CALL_LIMIT = 64
local STEP_LIMIT = 100000

-- Words are Lua integers, which already wrap at 64 bits; only the unsigned
-- reading of a word needs help, since Lua has no unsigned division.
local function udiv(n, d)
  if d < 0 then
    return math.ult(n, d) and 0 or 1
  end
  local q = ((n >> 1) // d) << 1
  if not math.ult(n - q * d, d) then
    q = q + 1
  end
  return q
end

local function umod(n, d)
  return n - udiv(n, d) * d
end

local function unsigned_string(v)
  if v >= 0 then
    return string.format("%d", v)
  end
  return string.format("%d%d", udiv(v, 10), umod(v, 10))
end

-- The exact result of a checked instruction, or nil when it does not fit a word.
local function checked(op, b, a)
  if op == "addv" then
    local r = b + a
    if (a >= 0) == (r >= b) then
      return r
    end
  elseif op == "subv" then
    local r = b - a
    if (a >= 0) == (r <= b) then
      return r
    end
  elseif a == 0 or b == 0 then
    return 0
  elseif not ((a == -1 and b == math.mininteger) or (b == -1 and a == math.mininteger)) then
    local r = b * a
    if r // a == b and r % a == 0 then
      return r
    end
  end
  return nil
end

local function bool(b)
  return b and 1 or 0
end

-- `//` floors, but the machine truncates toward zero.
local function trunc_div(b, a)
  local q = b // a
  if b % a ~= 0 and (b < 0) ~= (a < 0) then
    q = q + 1
  end
  return q
end

local function arith_shift(b, n)
  if b >= 0 then
    return b >> n
  end
  return ~((~b) >> n)
end

local BINARY = {
  add = function(b, a) return b + a end,
  sub = function(b, a) return b - a end,
  mul = function(b, a) return b * a end,
  div = function(b, a) return trunc_div(b, a) end,
  mod = function(b, a) return b - trunc_div(b, a) * a end,
  ["and"] = function(b, a) return b & a end,
  ["or"] = function(b, a) return b | a end,
  xor = function(b, a) return b ~ a end,
  shl = function(b, a) return b << (a & (WORD_BITS - 1)) end,
  shr = function(b, a) return b >> (a & (WORD_BITS - 1)) end,
  sar = function(b, a) return arith_shift(b, a & (WORD_BITS - 1)) end,
  eq = function(b, a) return bool(b == a) end,
  ne = function(b, a) return bool(b ~= a) end,
  lt = function(b, a) return bool(b < a) end,
  le = function(b, a) return bool(b <= a) end,
  ltu = function(b, a) return bool(math.ult(b, a)) end,
  divu = udiv,
  modu = umod,
  addv = function(b, a) return checked("addv", b, a) end,
  subv = function(b, a) return checked("subv", b, a) end,
  mulv = function(b, a) return checked("mulv", b, a) end,
}

local OPS = {
  push = { pops = 0, grows = true, operand = true },
  pop = { pops = 1 },
  dup = { pops = 1, grows = true },
  swap = { pops = 2 },
  over = { pops = 2, grows = true },
  rot = { pops = 3 },
  neg = { pops = 1 },
  ["not"] = { pops = 1 },
  jmp = { pops = 0, operand = true },
  jz = { pops = 1, operand = true },
  jnz = { pops = 1, operand = true },
  call = { pops = 0, operand = true },
  ret = { pops = 0 },
  load = { pops = 1 },
  store = { pops = 2 },
  ld = { pops = 0, grows = true, operand = true },
  st = { pops = 1, operand = true },
  print = { pops = 1 },
  printx = { pops = 1 },
  printu = { pops = 1 },
  halt = { pops = 0 },
}
for name in pairs(BINARY) do
  OPS[name] = { pops = 2, binary = true }
end

local DIVISIONS = { div = true, mod = true, divu = true, modu = true }
local CHECKED = { addv = true, subv = true, mulv = true }
local JUMPS = { jmp = true, jz = true, jnz = true, call = true }

-- Errors travel as tables through error() and are told apart by kind.
local function asm_error(line, message)
  error({ kind = "asm", line = line, message = message }, 0)
end

local function vm_error(message)
  error({ kind = "vm", message = message }, 0)
end

local function is_name(s)
  return s:match("^[A-Za-z_][A-Za-z0-9_]*$") ~= nil
end

local function is_decimal(s)
  return s:match("^%-?%d+$") ~= nil
end

-- tonumber turns a numeral that does not fit an integer into a float, and a
-- float can equal the most negative word even when the numeral is below it.
local function parse_decimal(text, line)
  local v = tonumber(text)
  if math.type(v) ~= "integer" then
    asm_error(line, "operand out of range")
  end
  return v
end

-- A hex literal is a bit pattern, so its top bit is the sign; tonumber wraps
-- hex numerals silently, so the length is checked first.
local function parse_hex(text, line)
  local digits = text:sub(3):gsub("^0+", "")
  if #digits > HEX_DIGITS then
    asm_error(line, "operand out of range")
  end
  if digits == "" then
    return 0
  end
  return tonumber(digits, 16)
end

-- Returns nil when the text is not a literal at all.
local function parse_literal(text, line)
  if is_decimal(text) then
    return parse_decimal(text, line)
  end
  if text:match("^0x%x+$") then
    return parse_hex(text, line)
  end
  if #text == 3 and text:sub(1, 1) == "'" and text:sub(3, 3) == "'" then
    return text:byte(2)
  end
  return nil
end

local function parse_operand(text, line)
  local value = parse_literal(text, line)
  if value ~= nil then
    return { value = value, line = line }
  end
  if is_name(text) then
    return { value = 0, name = text, line = line }
  end
  asm_error(line, "bad operand " .. text)
end

local Assembler = {}
Assembler.__index = Assembler

function Assembler.new()
  return setmetatable({ code = {}, data = {}, names = {} }, Assembler)
end

function Assembler:define(name, value, line)
  if self.names[name] ~= nil then
    asm_error(line, "duplicate name " .. name)
  end
  self.names[name] = value
end

function Assembler:directive(tokens, line)
  local kind = tokens[1]
  if kind == ".const" then
    if #tokens < 3 then
      asm_error(line, "missing operand")
    elseif #tokens > 3 then
      asm_error(line, "too many operands")
    elseif not is_name(tokens[2]) then
      asm_error(line, "bad name " .. tokens[2])
    end
    local value = parse_literal(tokens[3], line)
    if value == nil then
      asm_error(line, "bad operand " .. tokens[3])
    end
    self:define(tokens[2], value, line)
  elseif kind == ".data" then
    if #tokens < 3 then
      asm_error(line, "missing operand")
    end
    local addr = is_decimal(tokens[2]) and tonumber(tokens[2])
    if not addr or addr < 0 or addr >= MEMORY_SIZE then
      asm_error(line, "bad address")
    end
    local values = {}
    for i = 3, #tokens do
      values[#values + 1] = parse_operand(tokens[i], line)
    end
    if addr + #values > MEMORY_SIZE then
      asm_error(line, "data out of range")
    end
    self.data[#self.data + 1] = { addr = math.tointeger(addr), values = values }
  else
    asm_error(line, "unknown directive " .. kind)
  end
end

function Assembler:statement(tokens, line)
  local op = tokens[1]
  local info = OPS[op]
  if info == nil then
    asm_error(line, "unknown instruction " .. op)
  end
  if #tokens > 2 then
    asm_error(line, "too many operands")
  end
  if info.operand and #tokens < 2 then
    asm_error(line, "missing operand")
  end
  if not info.operand and #tokens > 1 then
    asm_error(line, "unexpected operand")
  end
  local arg = info.operand and parse_operand(tokens[2], line) or nil
  self.code[#self.code + 1] = { op = op, info = info, arg = arg }
end

function Assembler:line(text, line)
  text = text:match("^[^;]*")
  local tokens = {}
  for t in text:gmatch("%S+") do
    tokens[#tokens + 1] = t
  end
  if #tokens > 0 and tokens[1]:sub(-1) == ":" then
    local label = tokens[1]:sub(1, -2)
    if not is_name(label) then
      asm_error(line, "bad label " .. tokens[1])
    end
    -- Addresses count from 0, Lua arrays from 1.
    self:define(label, #self.code, line)
    table.remove(tokens, 1)
  end
  if #tokens == 0 then
    return
  end
  if tokens[1]:sub(1, 1) == "." then
    self:directive(tokens, line)
  else
    self:statement(tokens, line)
  end
end

function Assembler:assemble(source)
  local number = 0
  for text in (source .. "\n"):gmatch("([^\n]*)\n") do
    number = number + 1
    self:line(text, number)
  end
  local pending = {}
  for _, ins in ipairs(self.code) do
    if ins.arg then
      pending[#pending + 1] = ins.arg
    end
  end
  for _, block in ipairs(self.data) do
    for _, v in ipairs(block.values) do
      pending[#pending + 1] = v
    end
  end
  for i, o in ipairs(pending) do
    o.order = i
  end
  table.sort(pending, function(x, y)
    if x.line ~= y.line then
      return x.line < y.line
    end
    return x.order < y.order
  end)
  for _, o in ipairs(pending) do
    if o.name then
      local v = self.names[o.name]
      if v == nil then
        asm_error(o.line, "undefined name " .. o.name)
      end
      o.value = v
    end
  end
  return { code = self.code, data = self.data }
end

local Machine = {}
Machine.__index = Machine

function Machine.new(program)
  local memory = {}
  for i = 0, MEMORY_SIZE - 1 do
    memory[i] = 0
  end
  for _, block in ipairs(program.data) do
    for i, v in ipairs(block.values) do
      memory[block.addr + i - 1] = v.value
    end
  end
  return setmetatable({
    code = program.code,
    memory = memory,
    stack = {},
    calls = {},
    pc = 0,
    steps = 0,
    output = {},
  }, Machine)
end

function Machine:top()
  return self.stack[#self.stack]
end

function Machine:pop()
  local st = self.stack
  local v = st[#st]
  st[#st] = nil
  return v
end

function Machine:push(v)
  self.stack[#self.stack + 1] = v
end

function Machine:takes_jump(op)
  if op == "jz" then
    return self:top() == 0
  elseif op == "jnz" then
    return self:top() ~= 0
  end
  return JUMPS[op] == true
end

local function valid_address(v)
  return v >= 0 and v < MEMORY_SIZE
end

-- Raises the error the instruction would fail with, before it changes anything.
function Machine:check(ins)
  local op, info = ins.op, ins.info
  local arg = ins.arg and ins.arg.value
  if self.steps == STEP_LIMIT then
    vm_error("step limit exceeded")
  elseif #self.stack < info.pops then
    vm_error("stack underflow")
  elseif DIVISIONS[op] and self:top() == 0 then
    vm_error("division by zero")
  elseif (op == "load" or op == "store") and not valid_address(self:top()) then
    vm_error("bad address")
  elseif (op == "ld" or op == "st") and not valid_address(arg) then
    vm_error("bad address")
  elseif info.grows and #self.stack == STACK_LIMIT then
    vm_error("stack overflow")
  elseif self:takes_jump(op) and (arg < 0 or arg > #self.code) then
    vm_error("bad jump")
  elseif op == "call" and #self.calls == CALL_LIMIT then
    vm_error("call stack overflow")
  elseif op == "ret" and #self.calls == 0 then
    vm_error("return without call")
  elseif CHECKED[op] and checked(op, self.stack[#self.stack - 1], self:top()) == nil then
    vm_error("overflow")
  end
end

function Machine:execute(ins)
  local op = ins.op
  local arg = ins.arg and ins.arg.value
  local st = self.stack
  local n = #st
  if ins.info.binary then
    local a = self:pop()
    local b = self:pop()
    self:push(BINARY[op](b, a))
  elseif op == "push" then
    self:push(arg)
  elseif op == "pop" then
    self:pop()
  elseif op == "dup" then
    self:push(st[n])
  elseif op == "swap" then
    st[n], st[n - 1] = st[n - 1], st[n]
  elseif op == "over" then
    self:push(st[n - 1])
  elseif op == "rot" then
    self:push(table.remove(st, n - 2))
  elseif op == "neg" then
    st[n] = -st[n]
  elseif op == "not" then
    st[n] = ~st[n]
  elseif op == "jmp" then
    self.pc = arg
  elseif op == "jz" then
    if self:pop() == 0 then
      self.pc = arg
    end
  elseif op == "jnz" then
    if self:pop() ~= 0 then
      self.pc = arg
    end
  elseif op == "call" then
    self.calls[#self.calls + 1] = self.pc
    self.pc = arg
  elseif op == "ret" then
    self.pc = table.remove(self.calls)
  elseif op == "load" then
    st[n] = self.memory[st[n]]
  elseif op == "store" then
    local addr = self:pop()
    self.memory[addr] = self:pop()
  elseif op == "ld" then
    self:push(self.memory[arg])
  elseif op == "st" then
    self.memory[arg] = self:pop()
  elseif op == "print" then
    self.output[#self.output + 1] = string.format("%d", self:pop())
  elseif op == "printx" then
    self.output[#self.output + 1] = string.format("%0" .. HEX_DIGITS .. "x", self:pop())
  elseif op == "printu" then
    self.output[#self.output + 1] = unsigned_string(self:pop())
  elseif op == "halt" then
    self.pc = #self.code
  else
    error("unhandled instruction " .. op)
  end
end

function Machine:run()
  while self.pc < #self.code do
    local ins = self.code[self.pc + 1]
    local ok, err = pcall(self.check, self, ins)
    if not ok then
      if type(err) ~= "table" then
        error(err, 0)
      end
      self.output[#self.output + 1] = string.format("error: %s at %d", err.message, self.pc)
      return
    end
    self.steps = self.steps + 1
    self.pc = self.pc + 1
    self:execute(ins)
  end
end

function Machine:report()
  local lines = {}
  for _, line in ipairs(self.output) do
    lines[#lines + 1] = line
  end
  lines[#lines + 1] = "steps: " .. self.steps
  local stack = { "stack:" }
  for _, v in ipairs(self.stack) do
    stack[#stack + 1] = string.format("%d", v)
  end
  lines[#lines + 1] = table.concat(stack, " ")
  local cells = { "memory:" }
  for addr = 0, MEMORY_SIZE - 1 do
    local v = self.memory[addr]
    if v ~= 0 then
      cells[#cells + 1] = string.format("%d:%d", addr, v)
    end
  end
  lines[#lines + 1] = table.concat(cells, " ")
  return lines
end

local function main()
  local source = io.read("a")
  local ok, result = pcall(function()
    return Assembler.new():assemble(source)
  end)
  if not ok then
    if type(result) ~= "table" then
      error(result, 0)
    end
    io.write(string.format("asm error at line %d: %s\n", result.line, result.message))
    return
  end
  local machine = Machine.new(result)
  machine:run()
  io.write(table.concat(machine:report(), "\n"), "\n")
end

main()
