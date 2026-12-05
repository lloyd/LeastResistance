local ledger = require("ledger")

local function money(v, scale)
  if scale == 0 then return string.format("%d", v) end
  local unit = 1
  for _ = 1, scale do unit = unit * 10 end
  local a = math.abs(v)
  return string.format("%s%d.%0" .. scale .. "d", v < 0 and "-" or "", a // unit, a % unit)
end

local client = ledger.connect()
local scales, dates, out = {}, {}, {}
local function emit(s) out[#out + 1] = s .. "\n" end

for name in io.read("a"):gmatch("%S+") do
  local code, err = client:@@lg_account_currency(«name»)
  if not code then
    if err:find("^invalid:") then
      emit(name .. ": invalid")
    elseif err:find("^not_found:") then
      emit(name .. ": not found")
    else
      error(err)
    end
  else
    if not scales[code] then scales[code] = assert(client:@@lg_currency_scale(«code»)) end
    local scale = scales[code]
    emit(name .. " " .. code)
    local after, total, n = 0, 0, 0
    while true do
      local page = assert(client:@@lg_register(«name, after, 100»))
      for _, line in ipairs(page) do
        local seq, amount = line[1], line[2]
        if not dates[seq] then
          local d = assert(client:@@lg_entry_date(«seq»))
          dates[seq] = string.format("%04d-%02d-%02d", d // 10000, d // 100 % 100, d % 100)
        end
        total = total + amount
        n = n + 1
        emit(string.format("%d %s %s %s", seq, dates[seq], money(amount, scale), money(total, scale)))
      end
      if #page < 100 then break end
      after = page[#page][1]
    end
    emit(string.format("lines %d balance %s", n, money(total, scale)))
  end
end
io.write(table.concat(out))
