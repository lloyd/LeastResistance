local ESCAPES = { ['"'] = '"', ["\\"] = "\\", ["$"] = "$", t = "\t" }

local function trim(s)
  return (s:gsub("^[ \t]+", ""):gsub("[ \t]+$", ""))
end

local function is_name(s)
  return s:match("^[a-z][a-z0-9_]*$") ~= nil
end

-- Errors travel as tables through error() and are told apart by kind.
local function parse_error(message)
  error({ kind = "parse", message = message }, 0)
end

local function query_error(message)
  error({ kind = "query", message = message }, 0)
end

-- Runs f and returns ok, result; errors of the given kind come back as
-- ok == false, anything else is raised again.
local function catch(kind, f, ...)
  local ok, result = pcall(f, ...)
  if not ok and (type(result) ~= "table" or result.kind ~= kind) then
    error(result, 0)
  end
  return ok, result
end

-- A string's parts are literal strings and reference tables { section, key };
-- a nil section names a key of the section the value is expanded for.
local function parse_parts(text, escapes)
  local parts, buf = {}, {}
  local function flush()
    if #buf > 0 then
      parts[#parts + 1] = table.concat(buf)
      buf = {}
    end
  end
  local i = 1
  while i <= #text do
    local c = text:sub(i, i)
    if escapes and c == "\\" then
      local e = ESCAPES[text:sub(i + 1, i + 1)]
      if e == nil then
        parse_error("bad escape")
      end
      buf[#buf + 1] = e
      i = i + 2
    elseif text:sub(i, i + 1) == "${" then
      local close = text:find("}", i, true)
      if not close then
        parse_error("bad reference")
      end
      local inner = text:sub(i + 2, close - 1)
      local ref
      if is_name(inner) then
        ref = { key = inner }
      else
        local sec, key = inner:match("^([^.]*)%.(.*)$")
        if not sec or not is_name(sec) or not is_name(key) then
          parse_error("bad reference")
        end
        ref = { section = sec, key = key }
      end
      flush()
      parts[#parts + 1] = ref
      i = close + 1
    else
      buf[#buf + 1] = c
      i = i + 1
    end
  end
  flush()
  return parts
end

-- Returns the index of the quote closing the string that opens at start.
local function scan_quoted(text, start)
  local i = start + 1
  while i <= #text do
    local c = text:sub(i, i)
    if c == "\\" then
      i = i + 2
    elseif c == '"' then
      return i
    else
      i = i + 1
    end
  end
  parse_error("unterminated string")
end

local function parse_scalar(text)
  if text == "true" or text == "false" then
    return { kind = "bool", flag = text == "true" }
  end
  if not text:match("^%-?%d+$") then
    return nil
  end
  -- tonumber gives a float for a numeral that does not fit an integer.
  local n = tonumber(text)
  if math.type(n) ~= "integer" then
    parse_error("integer out of range")
  end
  return { kind = "int", num = n }
end

local function skip_ws(text, i)
  while i <= #text and (text:sub(i, i) == " " or text:sub(i, i) == "\t") do
    i = i + 1
  end
  return i
end

local function parse_list(text)
  local items = {}
  local i = 2
  while true do
    i = skip_ws(text, i)
    if #items == 0 and text:sub(i, i) == "]" then
      i = i + 1
      break
    end
    if text:sub(i, i) == '"' then
      local close = scan_quoted(text, i)
      items[#items + 1] = { kind = "string", parts = parse_parts(text:sub(i + 1, close - 1), true) }
      i = close + 1
    else
      local stop = text:find("[,%]]", i) or #text + 1
      local item = parse_scalar(trim(text:sub(i, stop - 1)))
      if item == nil then
        parse_error("bad list")
      end
      items[#items + 1] = item
      i = stop
    end
    i = skip_ws(text, i)
    local c = text:sub(i, i)
    if c == "," then
      i = i + 1
    elseif c == "]" then
      i = i + 1
      break
    else
      parse_error("bad list")
    end
  end
  if trim(text:sub(i)) ~= "" then
    parse_error("bad list")
  end
  return { kind = "list", items = items }
end

local function parse_value(text)
  if text == "" then
    parse_error("missing value")
  end
  local scalar = parse_scalar(text)
  if scalar then
    return scalar
  end
  local first = text:sub(1, 1)
  if first == '"' then
    local close = scan_quoted(text, 1)
    if trim(text:sub(close + 1)) ~= "" then
      parse_error("trailing text")
    end
    return { kind = "string", parts = parse_parts(text:sub(2, close - 1), true) }
  elseif first == "[" then
    return parse_list(text)
  end
  return { kind = "string", parts = parse_parts(text, false) }
end

local Config = {}
Config.__index = Config

function Config.new()
  return setmetatable({ sections = {}, order = {} }, Config)
end

function Config:header(line)
  local inner = line:match("^%[(.*)%]$")
  if not inner then
    parse_error("bad section header")
  end
  local name, list = inner:match("^([^:]*):(.*)$")
  local parents = {}
  if name then
    for p in (list .. ","):gmatch("([^,]*),") do
      parents[#parents + 1] = trim(p)
      if not is_name(parents[#parents]) then
        parse_error("bad section header")
      end
    end
  else
    name = inner
  end
  name = trim(name)
  if not is_name(name) then
    parse_error("bad section header")
  end
  if list and self.sections[name] then
    parse_error("parents redeclared")
  end
  local seen, resolved = {}, {}
  for _, p in ipairs(parents) do
    if seen[p] then
      parse_error("duplicate parent " .. p)
    end
    seen[p] = true
    if not self.sections[p] then
      parse_error("unknown parent " .. p)
    end
    resolved[#resolved + 1] = self.sections[p]
  end
  if not self.sections[name] then
    self.sections[name] = { name = name, parents = resolved, entries = {} }
    self.order[#self.order + 1] = name
  end
  return self.sections[name]
end

function Config.store(section, key, value)
  section.entries[key] = value
end

function Config:entry(current, line)
  local eq = line:find("=", 1, true)
  if not eq then
    parse_error("missing =")
  end
  local key = trim(line:sub(1, eq - 1))
  if not is_name(key) then
    parse_error("bad key")
  end
  if not current then
    parse_error("key outside section")
  end
  local value = parse_value(trim(line:sub(eq + 1)))
  if current.entries[key] then
    parse_error("duplicate key " .. key)
  end
  Config.store(current, key, value)
end

function Config:parse(lines)
  local current
  for n, raw in ipairs(lines) do
    local line = trim(raw)
    local first = line:sub(1, 1)
    if line ~= "" and first ~= "#" and first ~= ";" then
      local ok, err = catch("parse", function()
        if first == "[" then
          current = self:header(line)
        else
          self:entry(current, line)
        end
      end)
      if not ok then
        parse_error(string.format("line %d: %s", n, err.message))
      end
    end
  end
end

function Config:section(name)
  local s = self.sections[name]
  if not s then
    query_error("no section " .. name)
  end
  return s
end

-- The section, then each parent's lineage in turn, each section once.
function Config.lineage(section)
  local order, seen = {}, {}
  local function visit(s)
    if seen[s] then
      return
    end
    seen[s] = true
    order[#order + 1] = s
    for _, p in ipairs(s.parents) do
      visit(p)
    end
  end
  visit(section)
  return order
end

-- The section of the lineage that holds key, or nil.
function Config.owner(section, key)
  for _, s in ipairs(Config.lineage(section)) do
    if s.entries[key] ~= nil then
      return s
    end
  end
  return nil
end

-- The value of key as seen from section, or nil.
function Config:lookup(section, key)
  local owner = Config.owner(section, key)
  return owner and owner.entries[key]
end

function Config:keys(section)
  local keys, seen = {}, {}
  for _, s in ipairs(Config.lineage(section)) do
    for k in pairs(s.entries) do
      if not seen[k] then
        seen[k] = true
        keys[#keys + 1] = k
      end
    end
  end
  table.sort(keys)
  return keys
end

function Config:value(sec, key)
  local v = self:lookup(self:section(sec), key)
  if v == nil then
    query_error(string.format("no key %s.%s", sec, key))
  end
  return v
end

-- Expands references; active holds the "section.key" pairs being expanded,
-- so a reference back into one of them is a cycle. A bare reference resolves
-- in the section the value is expanded for, which for an inherited value is
-- not the one holding it.
local Expander = {}
Expander.__index = Expander

function Expander.new(config, sec, key)
  return setmetatable({ config = config, active = { [sec .. "." .. key] = true } }, Expander)
end

function Expander:resolve(ref, context)
  local sec = ref.section or context
  local section = self.config.sections[sec]
  local value = section and self.config:lookup(section, ref.key)
  local pair = sec .. "." .. ref.key
  if not value then
    query_error("undefined reference " .. pair)
  end
  if self.active[pair] then
    query_error("reference cycle at " .. pair)
  end
  self.active[pair] = true
  local text = self:display(value, sec, false)
  self.active[pair] = nil
  return text
end

function Expander:display(value, context, quote)
  if value.kind == "int" then
    return string.format("%d", value.num)
  elseif value.kind == "bool" then
    return tostring(value.flag)
  elseif value.kind == "string" then
    local out = {}
    for _, p in ipairs(value.parts) do
      out[#out + 1] = type(p) == "string" and p or self:resolve(p, context)
    end
    local text = table.concat(out)
    return quote and '"' .. text .. '"' or text
  end
  local shown = {}
  for _, item in ipairs(value.items) do
    shown[#shown + 1] = self:display(item, context, true)
  end
  return "[" .. table.concat(shown, ", ") .. "]"
end

local function expand(config, sec, key, value)
  return Expander.new(config, sec, key):display(value, sec, false)
end

local function split_path(path)
  local sec, key = path:match("^([^.]*)%.(.*)$")
  if not sec or not is_name(sec) or not is_name(key) then
    query_error("bad query")
  end
  return sec, key
end

local function or_none(words)
  return #words > 0 and table.concat(words, " ") or "(none)"
end

local function sum(value)
  if value.kind == "int" then
    return string.format("%d", value.num)
  end
  if value.kind ~= "list" then
    query_error("not numeric")
  end
  for _, item in ipairs(value.items) do
    if item.kind ~= "int" then
      query_error("not numeric")
    end
  end
  local total = 0
  for _, item in ipairs(value.items) do
    local next_total = total + item.num
    -- Integer addition wraps, so an overflow shows as a total on the wrong side.
    if (item.num > 0 and next_total < total) or (item.num < 0 and next_total > total) then
      query_error("overflow")
    end
    total = next_total
  end
  return string.format("%d", total)
end

local ARITY = {
  sections = 0, keys = 1, get = 1, type = 1, has = 1, len = 1, sum = 1, dump = 1, unset = 1,
  origin = 1, lineage = 1,
}

local function set_query(config, line)
  local path, text = trim(line):match("^set[ \t]+(%S+)[ \t]+(.*)$")
  if not path then
    query_error("bad query")
  end
  local sec, key = split_path(path)
  local section = config:section(sec)
  local ok, value = catch("parse", parse_value, trim(text))
  if not ok then
    query_error(value.message)
  end
  Config.store(section, key, value)
  return { "ok" }
end

local function query(config, line)
  local words = {}
  for w in line:gmatch("[^ \t]+") do
    words[#words + 1] = w
  end
  local cmd = words[1]
  if cmd == "set" then
    return set_query(config, line)
  end
  if ARITY[cmd] == nil or #words ~= ARITY[cmd] + 1 then
    query_error("bad query")
  end
  if cmd == "sections" then
    return { or_none(config.order) }
  elseif cmd == "keys" then
    return { or_none(config:keys(config:section(words[2]))) }
  elseif cmd == "lineage" then
    local names = {}
    for _, s in ipairs(Config.lineage(config:section(words[2]))) do
      names[#names + 1] = s.name
    end
    return { table.concat(names, " ") }
  elseif cmd == "dump" then
    local s = config:section(words[2])
    local out = { "[" .. s.name .. "]" }
    for _, k in ipairs(config:keys(s)) do
      local ok, text = catch("query", expand, config, s.name, k, config:lookup(s, k))
      out[#out + 1] = ok and (k .. " = " .. text) or (k .. " ! " .. text.message)
    end
    return out
  end
  local sec, key = split_path(words[2])
  if cmd == "has" then
    return { tostring(config:lookup(config:section(sec), key) ~= nil) }
  elseif cmd == "unset" then
    local s = config:section(sec)
    if s.entries[key] == nil then
      query_error(string.format("no key %s.%s", sec, key))
    end
    s.entries[key] = nil
    return { "ok" }
  end
  local value = config:value(sec, key)
  if cmd == "type" then
    return { value.kind }
  elseif cmd == "origin" then
    return { Config.owner(config:section(sec), key).name }
  elseif cmd == "get" then
    return { expand(config, sec, key, value) }
  elseif cmd == "sum" then
    return { sum(value) }
  elseif value.kind == "list" then
    return { tostring(#value.items) }
  elseif value.kind == "string" then
    return { tostring(#expand(config, sec, key, value)) }
  end
  query_error("no length")
end

local function main()
  local input = io.read("a")
  local lines = {}
  for line in input:gmatch("([^\n]*)\n") do
    lines[#lines + 1] = line
  end
  local tail = input:match("([^\n]*)$")
  if tail ~= "" then
    lines[#lines + 1] = tail
  end
  local split = #lines + 1
  for i, line in ipairs(lines) do
    if trim(line) == "%%" then
      split = i
      break
    end
  end
  local config = Config.new()
  local config_lines = table.move(lines, 1, split - 1, 1, {})
  local ok, err = catch("parse", config.parse, config, config_lines)
  if not ok then
    io.write("error: ", err.message, "\n")
    return
  end
  local out = {}
  for i = split + 1, #lines do
    if lines[i]:match("%S") then
      local qok, result = catch("query", query, config, trim(lines[i]))
      if qok then
        for _, l in ipairs(result) do
          out[#out + 1] = l
        end
      else
        out[#out + 1] = "error: " .. result.message
      end
    end
  end
  if #out > 0 then
    io.write(table.concat(out, "\n"), "\n")
  end
end

main()
