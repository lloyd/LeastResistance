local quant = require("quant")

local client = quant.connect()

-- Runs one batch; returns nil, or the failing move's number and kind after rolling the batch back.
local function apply(line)
  local done, k = {}, 0
  for move in (line .. "; "):gmatch("(.-); ") do
    k = k + 1
    local src, dst, amount, unit = move:match("^(%S+) (%S+) (%S+) (%S+)$")
    local q = { amount = math.tointeger(tonumber(amount)), unit = unit }
    local ok, err = client:@@qu_withdraw(«src, q»)
    if ok then
      done[#done + 1] = { "withdrew", src, q }
      ok, err = client:@@qu_deposit(«dst, q»)
      if ok then done[#done + 1] = { "deposited", dst, q } end
    end
    if not ok then
      for i = #done, 1, -1 do
        local step, reg, dq = done[i][1], done[i][2], done[i][3]
        if step == "withdrew" then
          assert(client:@@qu_deposit(«reg, dq»))
        else
          assert(client:@@qu_withdraw(«reg, dq»))
        end
      end
      return k, err:match("^([a-z_]+):")
    end
  end
  return nil
end

local out, n = {}, 0
for line in io.read("a"):gmatch("[^\n]+") do
  n = n + 1
  local k, kind = apply(line)
  if k then
    out[#out + 1] = string.format("batch %d failed at move %d: %s", n, k, kind)
  else
    out[#out + 1] = string.format("batch %d ok", n)
  end
end
local after = ""
while true do
  local page = assert(client:@@qu_registers(«"", after, 100»))
  for _, reg in ipairs(page) do
    local q = assert(client:@@qu_load(«reg»))
    out[#out + 1] = reg .. " = " .. q.amount .. " " .. q.unit
  end
  if #page < 100 then break end
  after = page[#page]
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
