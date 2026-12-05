-- docweave: named documents built as trees of nodes. See docweave.md.
local M = {}

local FIXTURE = "docweave_fixture.txt"
local STATE = "docweave_state.txt"
local MAX_ATTRS = 8
local STYLES = { plain = "", bold = "*", italic = "_", code = "`" }
local BLOCKS = { section = true, para = true, list = true, table = true }
local HOLDS = {
  root = BLOCKS,
  section = BLOCKS,
  list = { item = true },
  table = { row = true },
  row = { cell = true },
  para = { span = true },
  item = { span = true },
  cell = { span = true },
  span = {},
}

local function fail(kind, msg) error({ kind, msg }, 0) end

local function matches(s, lo, hi, pattern)
  return type(s) == "string" and #s >= lo and #s <= hi and s:find(pattern) ~= nil
end

local function check(ok, what)
  if not ok then fail("invalid", what) end
end

local function check_name(s) check(matches(s, 1, 16, "^[a-z0-9_]+$"), "bad document name " .. tostring(s)) end
local function check_text(s) check(matches(s, 1, 64, "^[ -~]+$"), "bad text " .. tostring(s)) end
local function check_key(s) check(matches(s, 1, 16, "^[a-z0-9_%-]+$"), "bad key " .. tostring(s)) end
local function check_value(s) check(matches(s, 1, 32, "^[a-z0-9_.:%-]+$"), "bad value " .. tostring(s)) end
local function check_style(s) check(type(s) == "string" and STYLES[s] ~= nil, "bad style " .. tostring(s)) end
local function is_int(v) return math.type(v) == "integer" end
local function check_limit(v, hi) check(is_int(v) and v >= 1 and v <= hi, "bad limit " .. tostring(v)) end

local function new_node(id, parent, kind)
  return { id = id, parent = parent, kind = kind, text = "", style = "plain", ordered = false, columns = 0, attrs = {}, kids = {} }
end

local function copy_node(n)
  local c = new_node(n.id, n.parent, n.kind)
  c.text, c.style, c.ordered, c.columns = n.text, n.style, n.ordered, n.columns
  for k, v in pairs(n.attrs) do c.attrs[k] = v end
  for i, k in ipairs(n.kids) do c.kids[i] = k end
  return c
end

local function index_of(list, v)
  for i, x in ipairs(list) do
    if x == v then return i end
  end
  return nil
end

local Doc = {}
Doc.__index = Doc

local function new_doc(next_id)
  return setmetatable({ nodes = {}, count = 0, root = 0, next = next_id }, Doc)
end

function Doc:copy()
  local d = new_doc(self.next)
  d.root, d.count = self.root, self.count
  for i, n in pairs(self.nodes) do d.nodes[i] = copy_node(n) end
  return d
end

function Doc:put(n)
  self.nodes[n.id] = n
  self.count = self.count + 1
end

function Doc:forget(id)
  self.nodes[id] = nil
  self.count = self.count - 1
end

function Doc:add(parent, kind, at)
  local n = new_node(self.next, parent, kind)
  self.next = self.next + 1
  self:put(n)
  if parent ~= 0 then
    local kids = self.nodes[parent].kids
    if at == nil or at < 0 then
      kids[#kids + 1] = n.id
    else
      table.insert(kids, at + 1, n.id)
    end
  else
    self.root = n.id
  end
  return n
end

-- {node, depth} pairs in document order.
function Doc:order(start)
  local out, stack = {}, { { start or self.root, 0 } }
  while #stack > 0 do
    local top = table.remove(stack)
    local n = self.nodes[top[1]]
    out[#out + 1] = { n, top[2] }
    for k = #n.kids, 1, -1 do stack[#stack + 1] = { n.kids[k], top[2] + 1 } end
  end
  return out
end

function Doc:columns_of_row(row)
  return self.nodes[row.parent].columns
end

local function line(n)
  local head = string.format("node %d %d %s", n.id, n.parent, n.kind)
  if n.kind == "section" then return head .. " " .. n.text end
  if n.kind == "span" then return head .. " " .. n.style .. " " .. n.text end
  if n.kind == "list" then return head .. (n.ordered and " ordered" or " bullet") end
  if n.kind == "table" then return head .. " " .. n.columns end
  return head
end

local function parse(text)
  local docs, snags, stalls, cur = {}, {}, {}, nil
  for ln in (text .. "\n"):gmatch("([^\n]*)\n") do
    local name, nxt = ln:match("^doc (%S+) (%d+)")
    if name then
      cur = new_doc(math.tointeger(tonumber(nxt)))
      docs[name] = cur
    elseif cur and ln:match("^node ") then
      local id, parent, kind, rest = ln:match("^node (%d+) (%d+) (%S+) ?(.*)$")
      local n = new_node(math.tointeger(tonumber(id)), math.tointeger(tonumber(parent)), kind)
      if kind == "section" then
        n.text = rest
      elseif kind == "span" then
        n.style, n.text = rest:match("^(%S+) (.*)$")
      elseif kind == "list" then
        n.ordered = rest == "ordered"
      elseif kind == "table" then
        n.columns = math.tointeger(tonumber(rest))
      end
      cur:put(n)
      if n.parent ~= 0 then
        local kids = cur.nodes[n.parent].kids
        kids[#kids + 1] = n.id
      else
        cur.root = n.id
      end
    elseif cur and ln:match("^attr ") then
      local id, k, v = ln:match("^attr (%d+) (%S+) (%S+)")
      cur.nodes[math.tointeger(tonumber(id))].attrs[k] = v
    else
      local word, num = ln:match("^(%a+) (%d+)")
      if word == "snag" then
        snags[math.tointeger(tonumber(num))] = true
      elseif word == "stall" then
        stalls[math.tointeger(tonumber(num))] = true
      end
    end
  end
  return docs, snags, stalls
end

local function inline(doc, n)
  if n.kind == "span" then
    local w = STYLES[n.style]
    return w .. n.text .. w
  end
  local out = {}
  for i, k in ipairs(n.kids) do out[i] = inline(doc, doc.nodes[k]) end
  return table.concat(out)
end

local function lines(doc, n)
  if n.kind == "list" or n.kind == "table" then
    local out = {}
    for i, k in ipairs(n.kids) do out[i] = lines(doc, doc.nodes[k])[1] end
    return out
  end
  if n.kind == "item" then
    local lst = doc.nodes[n.parent]
    local mark = lst.ordered and (index_of(lst.kids, n.id) .. ". ") or "- "
    return { mark .. inline(doc, n) }
  end
  local out = { "|" }
  for _, k in ipairs(n.kids) do out[#out + 1] = " " .. inline(doc, doc.nodes[k]) .. " |" end
  return { table.concat(out) }
end

-- The blocks of a node, each a sequence of lines; depth counts the sections above it.
local function blocks(doc, n, depth, out)
  if n.kind == "section" then
    out[#out + 1] = { string.rep("#", depth + 1) .. " " .. n.text }
    for _, k in ipairs(n.kids) do blocks(doc, doc.nodes[k], depth + 1, out) end
  elseif n.kind == "root" then
    for _, k in ipairs(n.kids) do blocks(doc, doc.nodes[k], depth, out) end
  elseif #n.kids > 0 then
    out[#out + 1] = n.kind == "para" and { inline(doc, n) } or lines(doc, n)
  end
  return out
end

local function render(doc, n)
  local out = {}
  local k = n.kind
  if k == "root" or k == "section" or k == "para" or k == "list" or k == "table" then
    local depth, p = 0, n.parent
    while p ~= 0 do
      if doc.nodes[p].kind == "section" then depth = depth + 1 end
      p = doc.nodes[p].parent
    end
    for _, b in ipairs(blocks(doc, n, depth, {})) do
      if #out > 0 then out[#out + 1] = "" end
      for _, l in ipairs(b) do out[#out + 1] = l end
    end
  elseif k == "item" or k == "row" then
    out = lines(doc, n)
  else
    out = { inline(doc, n) }
  end
  if #out == 0 then return "" end
  return table.concat(out, "\n") .. "\n"
end

local function sorted_keys(t)
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys)
  return keys
end

local function set_attr(n, key, value)
  if n.attrs[key] == nil and #sorted_keys(n.attrs) >= MAX_ATTRS then
    fail("invalid", "node " .. n.id .. " has " .. MAX_ATTRS .. " attributes")
  end
  n.attrs[key] = value
end

local Client = {}
Client.__index = Client

-- Collects new nodes in a private copy of the document until committed.
local Builder = {}
Builder.__index = Builder

local function new_builder(client, name, doc, base, at, fresh)
  return setmetatable({
    _c = client, _name = name, _doc = doc, _stack = { base }, _at = at, _fresh = fresh,
    _closed = false, _broken = false, _made = 0, _last = 0,
  }, Builder)
end

function Builder:_live()
  if self._closed then fail("invalid", "builder is closed") end
  if self._broken then fail("broken", "builder is broken") end
end

function Builder:_top()
  return self._doc.nodes[self._stack[#self._stack]]
end

function Builder:_fits(kind)
  local top = self:_top()
  if not HOLDS[top.kind][kind] then fail("nesting", "a " .. kind .. " cannot go in a " .. top.kind) end
  if kind == "cell" and #top.kids >= self._doc:columns_of_row(top) then fail("nesting", "the row is full") end
end

function Builder:_make(kind)
  local c = self._c
  c._made = c._made + 1
  if c._snags[c._made] then
    self._broken = true
    fail("broken", "the store failed to create a node")
  end
  local at = -1
  if #self._stack == 1 and self._at >= 0 then
    at = self._at
    self._at = self._at + 1
  end
  local n = self._doc:add(self._stack[#self._stack], kind, at)
  self._made = self._made + 1
  self._last = n.id
  return n
end

function Builder:_open(kind, set, check_arg)
  return self._c:_run(function()
    self:_live()
    if check_arg then check_arg() end
    self:_fits(kind)
    local n = self:_make(kind)
    if set then set(n) end
    self._stack[#self._stack + 1] = n.id
    return self
  end)
end

function Builder:_close(kind)
  return self._c:_run(function()
    self:_live()
    local top = self:_top()
    if #self._stack == 1 or top.kind ~= kind then fail("nesting", "the innermost open node is not a " .. kind) end
    if kind == "row" and #top.kids ~= self._doc:columns_of_row(top) then fail("nesting", "the row is not full") end
    self._stack[#self._stack] = nil
    return self
  end)
end

function Builder:_span(text, style)
  local n = self:_make("span")
  n.text, n.style = text, style
end

function Builder:_add_span(text, style)
  return self._c:_run(function()
    self:_live()
    check_text(text)
    check_style(style)
    self:_fits("span")
    self:_span(text, style)
    return self
  end)
end

function Builder:_whole(kind, text)
  return self._c:_run(function()
    self:_live()
    check_text(text)
    self:_fits(kind)
    local n = self:_make(kind)
    self._stack[#self._stack + 1] = n.id
    local ok, err = pcall(self._span, self, text, "plain")
    self._stack[#self._stack] = nil
    if not ok then error(err, 0) end
    return self
  end)
end

function Builder:_seal()
  self:_live()
  if #self._stack > 1 then fail("nesting", "a node is still open") end
  local c = self._c
  c._tried = c._tried + 1
  if c._stalls[c._tried] then fail("busy", "the store is busy") end
  c._docs[self._name] = self._doc
  self:_discard()
  return self._made
end

function Builder:_discard()
  self._closed = true
  self._c._locks[self._name] = nil
end

function Builder:@@dw_commit()
  return self._c:_run(function() return self:_seal() end)
end

function Builder:@@dw_abandon()
  return self._c:_run(function()
    if self._closed then fail("invalid", "builder is closed") end
    self:_discard()
    return true
  end)
end

function Builder:@@dw_open_section(«title»)
  return self:_open("section", function(n) n.text = title end, function() check_text(title) end)
end

function Builder:@@dw_close_section() return self:_close("section") end

function Builder:@@dw_open_para() return self:_open("para") end

function Builder:@@dw_close_para() return self:_close("para") end

function Builder:@@dw_open_list(«ordered»)
  return self:_open("list", function(n) n.ordered = ordered end,
    function() check(type(ordered) == "boolean", "bad flag " .. tostring(ordered)) end)
end

function Builder:@@dw_close_list() return self:_close("list") end

function Builder:@@dw_open_item() return self:_open("item") end

function Builder:@@dw_close_item() return self:_close("item") end

function Builder:@@dw_open_table(«columns»)
  return self:_open("table", function(n) n.columns = columns end,
    function() check(is_int(columns) and columns >= 1 and columns <= 8, "bad column count " .. tostring(columns)) end)
end

function Builder:@@dw_close_table() return self:_close("table") end

function Builder:@@dw_open_row() return self:_open("row") end

function Builder:@@dw_close_row() return self:_close("row") end

function Builder:@@dw_open_cell() return self:_open("cell") end

function Builder:@@dw_close_cell() return self:_close("cell") end

function Builder:@@dw_plain(«text») return self:_add_span(text, "plain") end

function Builder:@@dw_styled(«text, style») return self:_add_span(text, style) end

function Builder:@@dw_para(«text») return self:_whole("para", text) end

function Builder:@@dw_item(«text») return self:_whole("item", text) end

function Builder:@@dw_cell(«text») return self:_whole("cell", text) end

function Builder:@@dw_attr(«key, value»)
  return self._c:_run(function()
    self:_live()
    check_key(key)
    check_value(value)
    if #self._stack == 1 and not self._fresh then fail("nesting", "the graft's base is not the builder's") end
    set_attr(self:_top(), key, value)
    return self
  end)
end

function Builder:@@dw_last_id()
  return self._c:_run(function()
    self:_live()
    return self._last
  end)
end

function Client:_dump()
  local out = {}
  for _, name in ipairs(sorted_keys(self._docs)) do
    local d = self._docs[name]
    out[#out + 1] = "doc " .. name .. " " .. d.next .. "\n"
    for _, e in ipairs(d:order()) do
      local n = e[1]
      out[#out + 1] = line(n) .. "\n"
      for _, k in ipairs(sorted_keys(n.attrs)) do
        out[#out + 1] = "attr " .. n.id .. " " .. k .. " " .. n.attrs[k] .. "\n"
      end
    end
  end
  return table.concat(out)
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self._calls = self._calls + 1
  local ok, a = pcall(fn)
  if self._save then
    local f = assert(io.open(self._save, "w"))
    f:write(self:_dump(), "calls ", self._calls, "\n")
    f:close()
  end
  if ok then return a end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

-- Raises a failure returned as nil, "kind: message" again as {kind, message}.
local function reraise(err)
  if type(err) == "string" then
    local kind, msg = err:match("^([a-z_]+): (.*)$")
    if kind then error({ kind, msg }, 0) end
  end
  error(err, 0)
end

function Client:_doc(name)
  local d = self._docs[name]
  if not d then fail("not_found", "no document " .. name) end
  return d
end

function Client:_writable(name)
  if self._locks[name] then fail("conflict", "document " .. name .. " is locked") end
end

function Client:_node(doc, node)
  local n = is_int(node) and doc.nodes[node] or nil
  if not n then fail("not_found", "no node " .. tostring(node)) end
  return n
end

function Client:_start(name)
  check_name(name)
  if self._docs[name] then fail("conflict", "document " .. name .. " exists") end
  self:_writable(name)
  local doc = new_doc(1)
  doc:add(0, "root")
  local b = new_builder(self, name, doc, doc.root, -1, true)
  self._locks[name] = b
  return b
end

local function check_index(index, count)
  check(is_int(index) and index >= -1 and index <= count, "bad index " .. tostring(index))
end

function Client:_read(doc, node, fn)
  return self:_run(function()
    check_name(doc)
    local d = self:_doc(doc)
    return fn(d, self:_node(d, node))
  end)
end

function Client:_edit(doc, node, fn, check_args)
  return self:_run(function()
    check_name(doc)
    if check_args then check_args() end
    local d = self:_doc(doc)
    self:_writable(doc)
    return fn(d, self:_node(d, node))
  end)
end

function Client:@@dw_docs(«after, limit»)
  return self:_run(function()
    check_limit(limit, 50)
    local out = {}
    for _, n in ipairs(sorted_keys(self._docs)) do
      if n > after and #out < limit then out[#out + 1] = n end
    end
    return out
  end)
end

function Client:@@dw_exists(«doc»)
  return self:_run(function()
    check_name(doc)
    return self._docs[doc] ~= nil
  end)
end

function Client:@@dw_drop(«doc»)
  return self:_run(function()
    check_name(doc)
    self:_doc(doc)
    self:_writable(doc)
    self._docs[doc] = nil
    return true
  end)
end

function Client:@@dw_copy(«src, dst»)
  return self:_run(function()
    check_name(src)
    check_name(dst)
    local d = self:_doc(src)
    self:_writable(dst)
    if self._docs[dst] then fail("conflict", "document " .. dst .. " exists") end
    self._docs[dst] = d:copy()
    return true
  end)
end

function Client:@@dw_rename(«src, dst»)
  return self:_run(function()
    check_name(src)
    check_name(dst)
    local d = self:_doc(src)
    self:_writable(src)
    self:_writable(dst)
    if self._docs[dst] then fail("conflict", "document " .. dst .. " exists") end
    self._docs[src] = nil
    self._docs[dst] = d
    return true
  end)
end

function Client:@@dw_size(«doc»)
  return self:_run(function()
    check_name(doc)
    return self:_doc(doc).count
  end)
end

function Client:@@dw_render(«doc, node»)
  return self:_read(doc, node, render)
end

function Client:@@dw_begin(«doc»)
  return self:_run(function() return self:_start(doc) end)
end

function Client:@@dw_graft(«doc, parent, index»)
  return self:_run(function()
    check_name(doc)
    local d = self:_doc(doc)
    self:_writable(doc)
    local p = self:_node(d, parent)
    if p.kind == "span" then fail("nesting", "a span holds no nodes") end
    check_index(index, #p.kids)
    local b = new_builder(self, doc, d:copy(), parent, index, false)
    self._locks[doc] = b
    return b
  end)
end

-- The plan fails by raising an error or by returning nil or false with a message.
function Client:@@dw_build(«doc, plan»)
  return self:_run(function()
    local b = self:_start(doc)
    local ok, r, err = pcall(plan, b)
    if ok and not r and err ~= nil then ok, r = false, err end
    if ok then ok, r = pcall(b._seal, b) end
    if not b._closed then b:_discard() end
    if not ok then reraise(r) end
    return r
  end)
end

function Client:@@dw_root(«doc»)
  return self:_run(function()
    check_name(doc)
    return self:_doc(doc).root
  end)
end

function Client:@@dw_parent(«doc, node»)
  return self:_read(doc, node, function(_, n) return n.parent end)
end

function Client:@@dw_children(«doc, node»)
  return self:_read(doc, node, function(_, n)
    local out = {}
    for i, k in ipairs(n.kids) do out[i] = k end
    return out
  end)
end

function Client:@@dw_kind(«doc, node»)
  return self:_read(doc, node, function(_, n) return n.kind end)
end

function Client:@@dw_text_of(«doc, node»)
  return self:_read(doc, node, function(_, n)
    if n.kind ~= "section" and n.kind ~= "span" then fail("nesting", "a " .. n.kind .. " has no text of its own") end
    return n.text
  end)
end

function Client:@@dw_style_of(«doc, node»)
  return self:_read(doc, node, function(_, n)
    if n.kind ~= "span" then fail("nesting", "a " .. n.kind .. " has no style") end
    return n.style
  end)
end

function Client:@@dw_walk(«doc, after, limit»)
  return self:_run(function()
    check_name(doc)
    check_limit(limit, 50)
    local d = self:_doc(doc)
    local order = d:order()
    local start = 1
    if after ~= 0 then
      self:_node(d, after)
      for i, e in ipairs(order) do
        if e[1].id == after then start = i + 1 end
      end
    end
    local out = {}
    for i = start, math.min(#order, start + limit - 1) do
      out[#out + 1] = { order[i][1].id, order[i][2], order[i][1].kind }
    end
    return out
  end)
end

function Client:@@dw_find(«doc, key, value»)
  return self:_run(function()
    check_name(doc)
    check_key(key)
    check_value(value)
    local out = {}
    for _, e in ipairs(self:_doc(doc):order()) do
      if e[1].attrs[key] == value then out[#out + 1] = e[1].id end
    end
    return out
  end)
end

function Client:@@dw_get_attr(«doc, node, key»)
  return self:_run(function()
    check_name(doc)
    check_key(key)
    local d = self:_doc(doc)
    local n = self:_node(d, node)
    if n.attrs[key] == nil then fail("not_found", "node " .. node .. " has no " .. key) end
    return n.attrs[key]
  end)
end

function Client:@@dw_attrs(«doc, node»)
  return self:_read(doc, node, function(_, n)
    local out = {}
    for _, k in ipairs(sorted_keys(n.attrs)) do out[#out + 1] = { k, n.attrs[k] } end
    return out
  end)
end

function Client:@@dw_set_attr(«doc, node, key, value»)
  return self:_edit(doc, node, function(_, n)
    set_attr(n, key, value)
    return true
  end, function()
    check_key(key)
    check_value(value)
  end)
end

function Client:@@dw_del_attr(«doc, node, key»)
  return self:_edit(doc, node, function(_, n)
    if n.attrs[key] == nil then fail("not_found", "node " .. node .. " has no " .. key) end
    n.attrs[key] = nil
    return true
  end, function() check_key(key) end)
end

function Client:@@dw_set_text(«doc, node, text»)
  return self:_edit(doc, node, function(d, n)
    if n.kind == "section" or n.kind == "span" then
      n.text = text
    elseif n.kind == "para" or n.kind == "item" or n.kind == "cell" then
      for _, k in ipairs(n.kids) do d:forget(k) end
      n.kids = {}
      d:add(n.id, "span").text = text
    else
      fail("nesting", "a " .. n.kind .. " has no text")
    end
    return true
  end, function() check_text(text) end)
end

function Client:@@dw_restyle(«doc, node, style»)
  return self:_edit(doc, node, function(_, n)
    if n.kind ~= "span" then fail("nesting", "a " .. n.kind .. " has no style") end
    n.style = style
    return true
  end, function() check_style(style) end)
end

function Client:@@dw_insert_para(«doc, parent, index, text»)
  return self:_edit(doc, parent, function(d, p)
    if not HOLDS[p.kind].para then fail("nesting", "a " .. p.kind .. " cannot hold a para") end
    check_index(index, #p.kids)
    local para = d:add(p.id, "para", index)
    d:add(para.id, "span").text = text
    return para.id
  end, function() check_text(text) end)
end

function Client:@@dw_delete(«doc, node»)
  return self:_edit(doc, node, function(d, n)
    if n.kind == "root" or n.kind == "cell" then fail("nesting", "a " .. n.kind .. " cannot be deleted") end
    local gone = d:order(n.id)
    local kids = d.nodes[n.parent].kids
    table.remove(kids, index_of(kids, n.id))
    for _, e in ipairs(gone) do d:forget(e[1].id) end
    return #gone
  end)
end

function Client:@@dw_move(«doc, node, parent, index»)
  return self:_run(function()
    check_name(doc)
    local d = self:_doc(doc)
    self:_writable(doc)
    local n = self:_node(d, node)
    local p = self:_node(d, parent)
    if n.kind == "root" or n.kind == "cell" then fail("nesting", "a " .. n.kind .. " cannot be moved") end
    local up = p.id
    while up ~= 0 do
      if up == n.id then fail("nesting", "cannot move a node into itself") end
      up = d.nodes[up].parent
    end
    if not HOLDS[p.kind][n.kind] then fail("nesting", "a " .. n.kind .. " cannot go in a " .. p.kind) end
    if n.kind == "row" and p.columns ~= d:columns_of_row(n) then
      fail("nesting", "the tables have different column counts")
    end
    check_index(index, #p.kids - (index_of(p.kids, n.id) and 1 or 0))
    local old = d.nodes[n.parent].kids
    table.remove(old, index_of(old, n.id))
    if index < 0 then
      p.kids[#p.kids + 1] = n.id
    else
      table.insert(p.kids, index + 1, n.id)
    end
    n.parent = p.id
    return true
  end)
end

-- Loads the store. Not counted as a call.
function M.connect()
  local text = ""
  local f = io.open(FIXTURE, "r")
  if f then
    text = f:read("a")
    f:close()
  end
  local docs, snags, stalls = parse(text)
  return setmetatable({
    _docs = docs, _snags = snags, _stalls = stalls, _locks = {},
    _made = 0, _tried = 0, _save = STATE, _calls = 0,
  }, Client)
end

return M
