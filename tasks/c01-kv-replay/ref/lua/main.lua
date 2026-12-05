local kvtape = require("kvtape")

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local tape = lines[1]:match("^tape%s+(%S+)")
local client = kvtape.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

-- Turns a failure into the line the script prints for it.
local function report(err)
  if err:find("^not_found:") then
    emit("missing")
  elseif err:find("^invalid:") then
    emit("invalid")
  else
    error(err)
  end
end

local ok, err = client:@@open(«tape»)
if not ok then
  if not err:find("^not_found:") then error(err) end
  assert(client:@@create(«tape»))
  emit("created " .. tape)
end

for i = 2, #lines do
  local f = {}
  for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
  local cmd = f[1]
  if cmd == "set" or cmd == "get" or cmd == "del" then
    local v, e
    if cmd == "set" then
      v, e = client:@@put(«tape, f[2], math.tointeger(f[3])»)
    elseif cmd == "get" then
      v, e = client:@@get(«tape, f[2]»)
    else
      v, e = client:@@remove(«tape, f[2]»)
    end
    if v == nil then report(e) else emit(tostring(v)) end
  elseif cmd == "has" then
    local v, e = client:@@contains(«tape, f[2]»)
    if v == nil then report(e) else emit(v and "yes" or "no") end
  elseif cmd == "count" then
    local v, e = client:@@size(«tape»)
    if v == nil then report(e) else emit(tostring(v)) end
  elseif cmd == "list" then
    local prefix = f[2] or ""
    local after, n = "", 0
    while true do
      local page, e = client:@@scan(«tape, prefix, after, 100»)
      if page == nil then
        report(e)
        break
      end
      for _, kv in ipairs(page) do emit(kv[1] .. " " .. kv[2]) end
      n = n + #page
      if #page < 100 then
        emit("listed " .. n)
        break
      end
      after = page[#page][1]
    end
  elseif cmd == "compact" then
    local v, e = client:@@compact(«tape»)
    if v == nil then report(e) else emit("dropped " .. v) end
  end
end
io.write(table.concat(out))
