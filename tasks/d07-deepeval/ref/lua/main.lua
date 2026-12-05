local M = 1000003
local OPS = { ["+"] = 1, ["*"] = 2, ["-"] = 3, max = 4, min = 5 }

local function fold(op, acc, v)
  if op == 1 then return (acc + v) % M
  elseif op == 2 then return acc * v % M
  elseif op == 3 then return (acc - v) % M
  elseif op == 4 then return acc > v and acc or v
  else return acc < v and acc or v end
end

-- Nesting reaches hundreds of thousands of levels, past what Lua's call stack
-- allows, so open expressions live on explicit stacks.
local function evaluate(line)
  local ops, accs, counts, sp = {}, {}, {}, 0
  local result = 0
  for tok in line:gmatch("%S+") do
    if tok:byte(1) == 40 then
      sp = sp + 1
      ops[sp], accs[sp], counts[sp] = OPS[tok:sub(2)], 0, 0
    else
      local num = tok:match("^%d+")
      local v = math.tointeger(tonumber(num))
      local closes = #tok - #num
      while true do
        if sp == 0 then
          result = v
          break
        end
        if counts[sp] == 0 then
          accs[sp] = v
        else
          accs[sp] = fold(ops[sp], accs[sp], v)
        end
        counts[sp] = counts[sp] + 1
        if closes == 0 then break end
        closes = closes - 1
        v = accs[sp]
        if ops[sp] == 3 and counts[sp] == 1 then v = (M - v) % M end
        sp = sp - 1
      end
    end
  end
  return result
end

local t = math.tointeger(tonumber(io.read("l")))
local out = {}
for k = 1, t do
  out[k] = evaluate(io.read("l"))
end
out[t + 1] = ""
io.write(table.concat(out, "\n"))
