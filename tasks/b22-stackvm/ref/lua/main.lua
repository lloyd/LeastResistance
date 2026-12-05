local POPS = { pop = 1, dup = 1, neg = 1, ["not"] = 1, jz = 1, jnz = 1, store = 1, print = 1,
  swap = 2, over = 2, add = 2, sub = 2, mul = 2, div = 2, mod = 2, eq = 2, lt = 2, gt = 2 }
local GROWS = { push = true, dup = true, over = true, load = true }

local function quot(b, a)
  local q = b // a
  if b % a ~= 0 and (b < 0) ~= (a < 0) then q = q + 1 end
  return q
end

local BIN = {
  add = function(b, a) return b + a end,
  sub = function(b, a) return b - a end,
  mul = function(b, a) return b * a end,
  div = quot,
  mod = function(b, a) return b - quot(b, a) * a end,
  eq = function(b, a) return b == a and 1 or 0 end,
  lt = function(b, a) return b < a and 1 or 0 end,
  gt = function(b, a) return b > a and 1 or 0 end,
}

local n, limit = io.read("n", "n", "l")
local prog = {}
for i = 0, n - 1 do
  local op, arg = io.read("l"):match("^(%a+) ?(%S*)")
  prog[i] = { op, math.tointeger(arg) }
end
local st, frames, out = {}, { { 0, { 0, 0, 0, 0, 0, 0, 0, 0 } } }, {}
local pc, steps = 0, 0
while pc < n do
  local op, arg = prog[pc][1], prog[pc][2]
  local err
  if steps == limit then err = "step limit exceeded"
  elseif #st < (POPS[op] or 0) then err = "stack underflow"
  elseif (op == "div" or op == "mod") and st[#st] == 0 then err = "division by zero"
  elseif GROWS[op] and #st == 1000 then err = "stack overflow"
  elseif op == "call" and #frames == 256 then err = "call stack overflow"
  elseif op == "ret" and #frames == 1 then err = "call stack underflow"
  end
  if err then
    out[#out + 1] = string.format("error: %s at %d", err, pc)
    break
  end
  steps = steps + 1
  pc = pc + 1
  local locals = frames[#frames][2]
  if op == "halt" then break
  elseif op == "push" then st[#st + 1] = arg
  elseif op == "pop" then st[#st] = nil
  elseif op == "dup" then st[#st + 1] = st[#st]
  elseif op == "over" then st[#st + 1] = st[#st - 1]
  elseif op == "swap" then st[#st], st[#st - 1] = st[#st - 1], st[#st]
  elseif op == "neg" then st[#st] = -st[#st]
  elseif op == "not" then st[#st] = st[#st] == 0 and 1 or 0
  elseif op == "jmp" then pc = arg
  elseif op == "jz" or op == "jnz" then
    local a = table.remove(st)
    if (a == 0) == (op == "jz") then pc = arg end
  elseif op == "call" then
    frames[#frames + 1] = { pc, { 0, 0, 0, 0, 0, 0, 0, 0 } }
    pc = arg
  elseif op == "ret" then pc = table.remove(frames)[1]
  elseif op == "load" then st[#st + 1] = locals[arg + 1]
  elseif op == "store" then locals[arg + 1] = table.remove(st)
  elseif op == "print" then out[#out + 1] = string.format("%d", table.remove(st))
  else
    local a = table.remove(st)
    st[#st] = BIN[op](st[#st], a)
  end
end
out[#out + 1] = "stack:" .. (#st > 0 and " " .. table.concat(st, " ") or "")
io.write(table.concat(out, "\n"), "\n")
