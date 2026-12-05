local kvtape = require("kvtape")

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local client = kvtape.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local tapes = {}
local first = true
for name in lines[1]:gmatch("%S+") do
  if first then
    first = false
  else
    local ok, err = client:@@open(«name»)
    if ok then
      tapes[#tapes + 1] = name
    elseif err:find("^not_found:") then
      emit(name .. " missing")
    elseif err:find("^invalid:") then
      emit(name .. " invalid")
    else
      error(err)
    end
  end
end

for i = 2, #lines do
  local prefix = lines[i]:match("^%s*sum%s+(%S+)") or ""
  local totals, keys = {}, {}
  for _, tape in ipairs(tapes) do
    local after = ""
    while true do
      local page = assert(client:@@scan(«tape, prefix, after, 100»))
      for _, kv in ipairs(page) do
        local t = totals[kv[1]]
        if not t then
          t = { 0, 0 }
          totals[kv[1]] = t
          keys[#keys + 1] = kv[1]
        end
        t[1] = t[1] + kv[2]
        t[2] = t[2] + 1
      end
      if #page < 100 then break end
      after = page[#page][1]
    end
  end
  table.sort(keys)
  local grand = 0
  for _, k in ipairs(keys) do
    emit(string.format("%s %d %d", k, totals[k][1], totals[k][2]))
    grand = grand + totals[k][1]
  end
  emit(string.format("matched %d total %d", #keys, grand))
end
io.write(table.concat(out))
