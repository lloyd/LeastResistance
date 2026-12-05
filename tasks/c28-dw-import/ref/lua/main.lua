local docweave = require("docweave")

local STYLES = { ["*"] = "bold", ["_"] = "italic", ["`"] = "code" }

local function segments(text)
  local out, plain, i = {}, "", 1
  while i <= #text do
    local ch = text:sub(i, i)
    local j = STYLES[ch] and text:find(ch, i + 1, true) or nil
    if j and j > i + 1 then
      if plain ~= "" then out[#out + 1] = { "plain", plain } end
      plain = ""
      out[#out + 1] = { STYLES[ch], text:sub(i + 1, j - 1) }
      i = j + 1
    else
      plain = plain .. ch
      i = i + 1
    end
  end
  if plain ~= "" then out[#out + 1] = { "plain", plain } end
  return out
end

local function classify(line)
  local hashes, title = line:match("^(#+) (.*)$")
  if hashes then return "heading", { #hashes, title } end
  if line:sub(1, 2) == "- " then return "bullet", line:sub(3) end
  local rest = line:match("^%d+%. (.*)$")
  if rest then return "ordered", rest end
  if #line >= 4 and line:sub(1, 2) == "| " and line:sub(-2) == " |" then
    local cells, inner, from = {}, line:sub(3, -3), 1
    while true do
      local at = inner:find(" | ", from, true)
      if not at then break end
      cells[#cells + 1] = inner:sub(from, at - 1)
      from = at + 3
    end
    cells[#cells + 1] = inner:sub(from)
    return "row", cells
  end
  local key, value = line:match("^@([^=]*)=(.*)$")
  if key then return "attr", { key, value } end
  return "para", line
end

-- Raises a failed call's message so one handler can report its kind.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local Import = {}
Import.__index = Import

local function new_import(builder)
  return setmetatable({ b = builder, sections = 0, block = nil }, Import)
end

function Import:inline(kind, text)
  local b = self.b
  local segs = segments(text)
  if #segs == 1 and segs[1][1] == "plain" then
    local t = segs[1][2]
    if kind == "para" then
      must(b:@@dw_para(«t»))
    elseif kind == "item" then
      must(b:@@dw_item(«t»))
    else
      must(b:@@dw_cell(«t»))
    end
    return
  end
  if kind == "para" then
    must(b:@@dw_open_para())
  elseif kind == "item" then
    must(b:@@dw_open_item())
  else
    must(b:@@dw_open_cell())
  end
  for _, s in ipairs(segs) do
    local style, t = s[1], s[2]
    if style == "plain" then
      must(b:@@dw_plain(«t»))
    else
      must(b:@@dw_styled(«t, style»))
    end
  end
  if kind == "para" then
    must(b:@@dw_close_para())
  elseif kind == "item" then
    must(b:@@dw_close_item())
  else
    must(b:@@dw_close_cell())
  end
end

function Import:end_block()
  if self.block == "row" then
    must(self.b:@@dw_close_table())
  elseif self.block then
    must(self.b:@@dw_close_list())
  end
  self.block = nil
end

function Import:line(kind, arg)
  local b = self.b
  if kind == "attr" then
    local key, value = arg[1], arg[2]
    must(b:@@dw_attr(«key, value»))
    return
  end
  if kind == "bullet" or kind == "ordered" or kind == "row" then
    if self.block ~= kind then
      self:end_block()
      if kind == "row" then
        must(b:@@dw_open_table(«#arg»))
      else
        must(b:@@dw_open_list(«kind == "ordered"»))
      end
      self.block = kind
    end
    if kind == "row" then
      must(b:@@dw_open_row())
      for _, cell in ipairs(arg) do self:inline("cell", cell) end
      must(b:@@dw_close_row())
    else
      self:inline("item", arg)
    end
    return
  end
  self:end_block()
  if kind == "heading" then
    local level, title = arg[1], arg[2]
    while self.sections >= level do
      must(b:@@dw_close_section())
      self.sections = self.sections - 1
    end
    must(b:@@dw_open_section(«title»))
    self.sections = self.sections + 1
  else
    self:inline("para", arg)
  end
end

function Import:finish()
  self:end_block()
  for _ = 1, self.sections do must(self.b:@@dw_close_section()) end
  return must(self.b:@@dw_commit())
end

local client = docweave.connect()
local out = {}
local name, imp = nil, nil

local function report(n, err)
  local kind = tostring(err):match("^([a-z_]+):")
  if not kind then error(err, 0) end
  out[#out + 1] = string.format("%s: %s at line %d\n", name, kind, n)
end

local n = 0
for line in io.read("a"):gmatch("([^\n]*)\n") do
  n = n + 1
  if name == nil then
    name = line:match("^doc (.*)$")
    local b, err = client:@@dw_begin(«name»)
    imp = b and new_import(b) or nil
    if not b then report(n, err) end
  elseif line == "end" then
    if imp then
      local ok, res = pcall(imp.finish, imp)
      if ok then
        out[#out + 1] = string.format("%s: %d nodes\n", name, res)
      else
        report(n, res)
        assert(imp.b:@@dw_abandon())
      end
    end
    name = nil
  elseif imp then
    local ok, err = pcall(imp.line, imp, classify(line))
    if not ok then
      report(n, err)
      assert(imp.b:@@dw_abandon())
      imp = nil
    end
  end
end
io.write(table.concat(out))
