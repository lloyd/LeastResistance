local function to_float(s)
  -- Without an exponent tonumber returns an integer, which keeps digits a double drops.
  if not s:find("[eE]") then s = s .. "e0" end
  return tonumber(s)
end

-- Lua compares strings with strcoll; the standalone interpreter stays in the C locale,
-- where that is plain unsigned byte order.
local CONV = {
  s = function(f) return f end,
  i = function(f) return (f:gsub("[A-Z]", string.lower)) end,
  n = function(f) return math.tointeger(tonumber(f)) end,
  f = to_float,
  l = function(f) return utf8.len(f) end,
}

local n = tonumber(io.read("l"))
local keys = {}
for k in io.read("l"):gmatch("[^,]+") do
  local col, typ, desc = k:match("^(%d+)(%a)(%-?)$")
  keys[#keys + 1] = { col = tonumber(col), conv = CONV[typ], desc = desc == "-" }
end

local recs = {}
for i = 1, n do
  local line = io.read("l")
  local fields = {}
  for f in (line .. "|"):gmatch("([^|]*)|") do fields[#fields + 1] = f end
  local r = { line = line, idx = i }
  for j, k in ipairs(keys) do r[j] = k.conv(fields[k.col]) end
  recs[i] = r
end

-- table.sort is not stable, so the input position breaks every tie.
table.sort(recs, function(a, b)
  for j, k in ipairs(keys) do
    local x, y = a[j], b[j]
    if x ~= y then
      if k.desc then return x > y end
      return x < y
    end
  end
  return a.idx < b.idx
end)

local out = {}
for i, r in ipairs(recs) do out[i] = r.line end
io.write(table.concat(out, "\n"), "\n")
