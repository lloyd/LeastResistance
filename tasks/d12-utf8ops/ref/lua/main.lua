-- Byte-wise ranges keep case mapping to ASCII whatever the C locale says.
local function upper(s) return (s:gsub("[a-z]", function(c) return string.char(c:byte() - 32) end)) end
local function lower(s) return (s:gsub("[A-Z]", function(c) return string.char(c:byte() + 32) end)) end

local function run(cmd)
  local tab = cmd:find("\t", 1, true)
  local head, text = cmd:sub(1, tab - 1), cmd:sub(tab + 1)
  local op, a, b = head:match("^(%a+) ?(%d*) ?(%d*)$")
  a, b = tonumber(a), tonumber(b)
  if op == "len" then
    local _, wide = text:gsub("[\xF0-\xF4]", "")
    local n = utf8.len(text)
    return string.format("%d %d %d", #text, n, n + wide)
  elseif op == "rev" then
    local cps = {}
    for ch in text:gmatch(utf8.charpattern) do cps[#cps + 1] = ch end
    local n = #cps
    for i = 1, n // 2 do cps[i], cps[n + 1 - i] = cps[n + 1 - i], cps[i] end
    return table.concat(cps)
  elseif op == "upper" then
    return upper(text)
  elseif op == "lower" then
    return lower(text)
  elseif op == "sub" then
    local from = utf8.offset(text, a + 1)
    if not from then return "" end
    local to = utf8.offset(text, a + b + 1) or #text + 1
    return text:sub(from, to - 1)
  elseif op == "trunc" then
    if a >= #text then return text end
    local p = a + 1
    while p > 1 and (text:byte(p) & 0xC0) == 0x80 do p = p - 1 end
    return text:sub(1, p - 1)
  elseif op == "at" then
    local p = utf8.offset(text, a + 1)
    if not p or p > #text then return "none" end
    return string.format("U+%04X", utf8.codepoint(text, p))
  elseif op == "pad" then
    return string.rep(".", a - utf8.len(text)) .. text
  end
  local sep = text:find("\t", 1, true)
  local needle, hay = text:sub(1, sep - 1), text:sub(sep + 1)
  -- Plain find: the needle may hold pattern characters such as % . ( [.
  local at = hay:find(needle, 1, true)
  return tostring(at and utf8.len(hay, 1, at - 1) or -1)
end

local n = tonumber(io.read("l"))
local out = {}
for i = 1, n do out[i] = run(io.read("l")) end
io.write(table.concat(out, "\n"), "\n")
