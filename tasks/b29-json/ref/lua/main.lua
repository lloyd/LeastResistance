local s = io.read("a")
local n = #s
local SIMPLE = { ['"'] = '"', ["\\"] = "\\", ["/"] = "/", b = "\b", f = "\f", n = "\n", r = "\r", t = "\t" }
local SHORT = { [34] = '\\"', [92] = "\\\\", [8] = "\\b", [12] = "\\f", [10] = "\\n", [13] = "\\r", [9] = "\\t" }

local function fail(at, msg)
  error({ at = at, msg = msg })
end

local function unexpected(i)
  fail(i, i > n and "unexpected end of input" or "unexpected character")
end

local function at(i, c)
  return s:sub(i, i) == c
end

local function skip_ws(i)
  return s:find("[^ \t\n\r]", i) or n + 1
end

local function quote(str)
  local out = { '"' }
  for _, cp in utf8.codes(str) do
    if SHORT[cp] then
      out[#out + 1] = SHORT[cp]
    elseif cp >= 0x20 and cp < 0x7f then
      out[#out + 1] = string.char(cp)
    elseif cp < 0x10000 then
      out[#out + 1] = string.format("\\u%04x", cp)
    else
      cp = cp - 0x10000
      out[#out + 1] = string.format("\\u%04x\\u%04x", 0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff))
    end
  end
  out[#out + 1] = '"'
  return table.concat(out)
end

-- The code unit of a well-formed \u escape at i, or nil.
local function hex4(i)
  local h = s:match("^\\u(%x%x%x%x)", i)
  return h and tonumber(h, 16)
end

local function str(i)
  local out = {}
  i = i + 1
  while true do
    local j = s:find('["\\\0-\31]', i) or n + 1
    out[#out + 1] = s:sub(i, j - 1)
    i = j
    if i > n then unexpected(i) end
    local c = s:sub(i, i)
    if c == '"' then return table.concat(out), i + 1 end
    if c ~= "\\" then fail(i, "control character in string") end
    local e = SIMPLE[s:sub(i + 1, i + 1)]
    if e then
      out[#out + 1] = e
      i = i + 2
    else
      local u = hex4(i)
      if not u then fail(i, "invalid escape") end
      if u >= 0xd800 and u <= 0xdfff then
        local lo = hex4(i + 6)
        if u >= 0xdc00 or not lo or lo < 0xdc00 or lo > 0xdfff then fail(i, "invalid surrogate") end
        u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00)
        i = i + 6
      end
      out[#out + 1] = utf8.char(u)
      i = i + 6
    end
  end
end

local function digits(i)
  local j = s:match("^%d+()", i)
  if not j then unexpected(i) end
  return j
end

local function number(start)
  local neg = at(start, "-")
  local i = neg and start + 1 or start
  local int_start = i
  i = at(i, "0") and i + 1 or digits(i)
  local mantissa, exp = s:sub(int_start, i - 1), 0
  if at(i, ".") then
    local j = digits(i + 1)
    mantissa = mantissa .. s:sub(i + 1, j - 1)
    exp = exp - (j - i - 1)
    i = j
  end
  if at(i, "e") or at(i, "E") then
    local j = (at(i + 1, "+") or at(i + 1, "-")) and i + 2 or i + 1
    local k = digits(j)
    exp = exp + math.tointeger(tonumber(s:sub(i + 1, k - 1)))
    i = k
  end
  -- The value is mantissa * 10^exp; compare it as a decimal string.
  local sig = mantissa:match("^0*(.*)$")
  if sig == "" then return "0", i end
  local trimmed = sig:match("^(.-)0*$")
  exp = exp + #sig - #trimmed
  if exp < 0 then fail(start, "number is not an integer") end
  if #trimmed + exp > 19 then fail(start, "number out of range") end
  local text = trimmed .. string.rep("0", exp)
  if #text == 19 and text > (neg and "9223372036854775808" or "9223372036854775807") then
    fail(start, "number out of range")
  end
  return (neg and "-" or "") .. text, i
end

local value

local function object(i)
  local members, keys = {}, {}
  i = skip_ws(i + 1)
  if at(i, "}") then return "{}", i + 1 end
  while true do
    i = skip_ws(i)
    if not at(i, '"') then unexpected(i) end
    local key, j = str(i)
    if members[key] then fail(i, "duplicate key") end
    i = skip_ws(j)
    if not at(i, ":") then unexpected(i) end
    members[key], i = value(i + 1)
    keys[#keys + 1] = key
    i = skip_ws(i)
    if at(i, "}") then
      -- Lua compares strings with strcoll, which is byte order in the C
      -- locale; byte order of UTF-8 is code point order.
      table.sort(keys)
      for k, key2 in ipairs(keys) do
        keys[k] = quote(key2) .. ":" .. members[key2]
      end
      return "{" .. table.concat(keys, ",") .. "}", i + 1
    end
    if not at(i, ",") then unexpected(i) end
    i = i + 1
  end
end

local function array(i)
  local items = {}
  i = skip_ws(i + 1)
  if at(i, "]") then return "[]", i + 1 end
  while true do
    items[#items + 1], i = value(i)
    i = skip_ws(i)
    if at(i, "]") then return "[" .. table.concat(items, ",") .. "]", i + 1 end
    if not at(i, ",") then unexpected(i) end
    i = i + 1
  end
end

function value(i)
  i = skip_ws(i)
  local c = s:sub(i, i)
  if c == "{" then return object(i) end
  if c == "[" then return array(i) end
  if c == '"' then
    local v, j = str(i)
    return quote(v), j
  end
  if c == "-" or c:find("^%d") then return number(i) end
  for _, word in ipairs({ "true", "false", "null" }) do
    if c == word:sub(1, 1) then
      for k = 1, #word do
        if not at(i + k - 1, word:sub(k, k)) then unexpected(i + k - 1) end
      end
      return word, i + #word
    end
  end
  unexpected(i)
end

local ok, out, finish = pcall(value, 1)
if ok then
  finish = skip_ws(finish)
  if finish <= n then
    ok, out = false, { at = finish, msg = "unexpected character" }
  end
end
if ok then
  io.write(out, "\n")
elseif type(out) == "table" then
  io.write(string.format("error at offset %d: %s\n", out.at - 1, out.msg))
else
  error(out, 0)
end
