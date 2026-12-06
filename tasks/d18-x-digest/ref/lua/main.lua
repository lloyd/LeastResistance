local docweave = require("docweave")
local kvtape = require("kvtape")
local pulse = require("pulse")

local PAGE = 100
local TRIES = 3
local NEXT = "next"

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

-- Raises a library failure so that a whole build can be undone in one place.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function int(s) return math.tointeger(tonumber(s)) end

local function window_prefix(finish) return string.format("w:%012d:", finish) end

local function sum(evs)
  local s = 0
  for _, e in ipairs(evs) do s = s + e.value end
  return s
end

local function parse(text)
  local cfg = { watches = {} }
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    if f[1] == "tape" then
      cfg.tape = f[2]
    elseif f[1] == "reports" then
      cfg.prefix = f[2]
    elseif f[1] == "index" then
      cfg.index = f[2]
    elseif f[1] == "window" then
      cfg.size, cfg.first, cfg.until_tick = int(f[2]), int(f[3]), int(f[4])
    elseif f[1] == "notify" then
      cfg.source = f[2]
    elseif f[1] == "follow" then
      local sub, floor, label = line:match("^%s*follow%s+(%S+)%s+(%S+) (.*)$")
      cfg.watches[#cfg.watches + 1] = { sub = int(sub), floor = int(floor), label = label, rejected = 0 }
    end
  end
  return cfg
end

local cfg = parse(io.read("a"))
local events, docs, tapes = pulse.connect(), docweave.connect(), kvtape.connect()
local out = {}
local clock = 0

local function say(text) out[#out + 1] = text end

-- Builds a document with a fresh builder from start(), running body on it
-- (body raises builder failures), and commits. Returns what the commit
-- returned, or nil and the failure that ended the attempt.
local function weave(start, body)
  for build = 1, TRIES do
    local b = assert(start())
    local ok, err = pcall(body, b)
    if not ok then
      assert(b:@@dw_abandon())
      if kind(err) ~= "broken" or build == TRIES then return nil, err end
    else
      for attempt = 1, TRIES do
        local made, cerr = b:@@dw_commit()
        if made ~= nil then return made end
        if kind(cerr) ~= "busy" or attempt == TRIES then
          assert(b:@@dw_abandon())
          return nil, cerr
        end
      end
    end
  end
end

local function redrive(sub)
  for _ = 1, TRIES do
    local moved, err = events:@@pu_redrive(«sub»)
    if moved ~= nil then return "redrove " .. moved end
    if kind(err) ~= "retryable" then error(err, 0) end
  end
  return "stalled"
end

local function attach()
  local attached = {}
  for _, w in ipairs(cfg.watches) do
    local handler = function(ev)
      if ev.value >= w.floor then return true end
      w.rejected = w.rejected + 1
      return false
    end
    local handled, err = events:@@pu_attach(«w.sub, handler»)
    if handled == nil then
      say(string.format("%d: %s", w.sub, kind(err)))
    else
      local text = string.format("%d: attached %d", w.sub, handled)
      if #assert(events:@@pu_dead_letters(«w.sub, 0, 1»)) > 0 then text = text .. " " .. redrive(w.sub) end
      say(text)
      attached[#attached + 1] = w
    end
  end
  return attached
end

-- The pending events up to tick finish, reading no further than needed.
local function due_events(sub, finish)
  local got, after = {}, 0
  while true do
    local page = assert(events:@@pu_pending(«sub, after, PAGE»))
    for _, e in ipairs(page) do
      if e.tick <= finish then got[#got + 1] = e end
    end
    if #page < PAGE or page[#page].tick > finish then return got end
    after = page[#page].id
  end
end

local function render(name, start, finish, report)
  return weave(function() return docs:@@dw_begin(«name») end, function(b)
    must(b:@@dw_attr(«"from", tostring(start)»))
    must(b:@@dw_attr(«"to", tostring(finish)»))
    for _, r in ipairs(report) do
      local w, evs = r.watch, r.events
      if #evs > 0 then
        must(b:@@dw_open_section(«w.label»))
        must(b:@@dw_attr(«"sub", tostring(w.sub)»))
        must(b:@@dw_open_list(«false»))
        for _, e in ipairs(evs) do
          local text = string.format("#%d at %d: %d", e.id, e.tick, e.value)
          must(b:@@dw_item(«text»))
        end
        must(b:@@dw_close_list())
        local total = "total " .. sum(evs)
        must(b:@@dw_para(«total»))
        must(b:@@dw_close_section())
      end
    end
  end)
end

local function count_events(report)
  local n = 0
  for _, r in ipairs(report) do n = n + #r.events end
  return n
end

local function record(finish, report)
  local tape, prefix = cfg.tape, window_prefix(finish)
  local live = {}
  for _, kv in ipairs(assert(tapes:@@scan(«tape, prefix, "", PAGE»))) do live[kv[1]] = kv[2] end
  local want = { { prefix .. "count", count_events(report) } }
  for _, r in ipairs(report) do
    if #r.events > 0 then want[#want + 1] = { prefix .. "sub:" .. r.watch.sub, sum(r.events) } end
  end
  for _, kv in ipairs(want) do
    local key, value = kv[1], kv[2]
    if live[key] ~= value then assert(tapes:@@put(«tape, key, value»)) end
  end
  assert(tapes:@@put(«tape, NEXT, finish»))
end

local function run_windows(watches, start)
  local done, total = 0, 0
  while start + cfg.size <= cfg.until_tick do
    local finish = start + cfg.size
    if clock < finish then
      assert(events:@@pu_advance_to(«finish»))
      clock = finish
    end
    local due, report = {}, {}
    for _, w in ipairs(watches) do
      due[w.sub] = due_events(w.sub, finish)
      local evs = {}
      for _, e in ipairs(due[w.sub]) do
        if e.tick > start then evs[#evs + 1] = e end
      end
      report[#report + 1] = { watch = w, events = evs }
    end
    local name = cfg.prefix .. finish
    local exists, err = docs:@@dw_exists(«name»)
    local made
    if exists == false then made, err = render(name, start, finish, report) end
    if exists == nil or (exists == false and made == nil) then
      say(string.format("%d: %s", finish, kind(err)))
      break
    end
    record(finish, report)
    local acked = 0
    for _, w in ipairs(watches) do
      local evs = due[w.sub]
      if #evs > 0 then acked = acked + assert(events:@@pu_ack(«w.sub, evs[#evs].id»)) end
    end
    local count = count_events(report)
    local how = made and ("made " .. made) or "kept"
    say(string.format("%d: %s %s events %d acked %d", finish, name, how, count, acked))
    done, total = done + 1, total + count
    start = finish
  end
  return done, total
end

-- The root of the existing index and the END of the last window it lists.
local function listed_upto(name)
  local root = assert(docs:@@dw_root(«name»))
  local kids = assert(docs:@@dw_children(«name, root»))
  if #kids == 0 then return root, 0 end
  local last = kids[#kids]
  local to, err = docs:@@dw_get_attr(«name, last, "to"»)
  if to == nil then
    if kind(err) ~= "not_found" then error(err, 0) end
    return root, 0
  end
  return root, int(to)
end

local function recorded_after(upto)
  local found, after = {}, ""
  while true do
    local page = assert(tapes:@@scan(«cfg.tape, "w:", after, PAGE»))
    for _, kv in ipairs(page) do
      local finish = int(kv[1]:sub(3, 14))
      if kv[1]:sub(-6) == ":count" and finish > upto then found[#found + 1] = { finish, kv[2] } end
    end
    if #page < PAGE then return found end
    after = page[#page][1]
  end
end

local function update_index()
  local name = cfg.index
  local exists, err = docs:@@dw_exists(«name»)
  if exists == nil then
    say("index: " .. kind(err))
    return
  end
  local root, upto = 0, 0
  if exists then root, upto = listed_upto(name) end
  local fresh = recorded_after(upto)
  if #fresh == 0 then
    say("index " .. name .. " added 0")
    return
  end
  local made, werr = weave(function()
    if exists then return docs:@@dw_graft(«name, root, -1») end
    return docs:@@dw_begin(«name»)
  end, function(b)
    for _, w in ipairs(fresh) do
      local text = string.format("%d: %d events", w[1], w[2])
      must(b:@@dw_open_para())
      must(b:@@dw_attr(«"to", tostring(w[1])»))
      must(b:@@dw_plain(«text»))
      must(b:@@dw_close_para())
    end
  end)
  if made == nil then
    say("index: " .. kind(werr))
    return
  end
  say(string.format("index %s added %d", name, #fresh))
end

local function notify(count)
  for _ = 1, TRIES do
    local id, err = events:@@pu_publish(«cfg.source, count»)
    if id ~= nil then
      say("notified " .. id)
      return
    end
    if kind(err) ~= "retryable" then
      say("notify " .. kind(err))
      return
    end
  end
  say("notify retryable")
end

local function main()
  local ok, err = tapes:@@open(«cfg.tape»)
  if not ok and kind(err) == "not_found" then ok, err = tapes:@@create(«cfg.tape») end
  if not ok then
    say("tape: " .. kind(err))
    return
  end
  local start, gerr = tapes:@@get(«cfg.tape, NEXT»)
  if start == nil then
    if kind(gerr) ~= "not_found" then error(gerr, 0) end
    start = cfg.first
  end
  say("start " .. start)
  clock = assert(events:@@pu_now())
  local watches = attach()
  local done, total = run_windows(watches, start)
  update_index()
  if total > 0 then notify(total) end
  local rejected = 0
  for _, w in ipairs(watches) do rejected = rejected + w.rejected end
  say(string.format("reported %d windows %d events rejected %d", done, total, rejected))
end

main()
io.write(table.concat(out, "\n"), "\n")
