local kvtape = require("kvtape")
local pulse = require("pulse")

local UPTO = "upto"
local PAGE = 100

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

local function event_key(id) return string.format("e:%010d", id) end

-- Repeats fn while it fails with retryable; returns its result, or nil and
-- the failure that ended it.
local function retried(fn)
  while true do
    local v, err = fn()
    if v ~= nil then return v end
    if kind(err) ~= "retryable" then return nil, err end
  end
end

local events, tapes = pulse.connect(), kvtape.connect()

-- Removes the event puts after the watermark; returns how many.
local function drop_tail(tape, watermark)
  local tail, after = 0, event_key(watermark)
  while true do
    local got = assert(tapes:@@scan(«tape, "e:", after, PAGE»))
    tail = tail + #got
    if #got < PAGE then break end
    after = got[#got][1]
  end
  if tail > 0 then
    local finish = assert(tapes:@@records(«tape»)) - tail
    assert(tapes:@@rewind(«tape, finish»))
  end
  return tail
end

local function pending_events(sub)
  local items, after = {}, 0
  while true do
    local got = assert(events:@@pu_pending(«sub, after, PAGE»))
    for _, e in ipairs(got) do items[#items + 1] = e end
    if #got < PAGE then return items end
    after = got[#got].id
  end
end

-- The text after "SUB: " and how many events were written.
local function drain(sub, tape, batch_size)
  local ok, err = events:@@pu_attach(«sub, function() return true end»)
  if not ok then return kind(err), 0 end
  ok, err = tapes:@@open(«tape»)
  if not ok and kind(err) == "not_found" then ok, err = tapes:@@create(«tape») end
  if not ok then return kind(err), 0 end
  if #assert(events:@@pu_dead_letters(«sub, 0, 1»)) > 0 then
    assert(retried(function() return events:@@pu_redrive(«sub») end))
  end
  local watermark
  watermark, err = tapes:@@get(«tape, UPTO»)
  if not watermark then
    if kind(err) ~= "not_found" then error(err, 0) end
    watermark = 0
  end
  local dropped = drop_tail(tape, watermark)
  local acked, fresh, old = 0, {}, false
  for _, e in ipairs(pending_events(sub)) do
    if e.id <= watermark then old = true else fresh[#fresh + 1] = e end
  end
  if old then acked = acked + assert(events:@@pu_ack(«sub, watermark»)) end
  for i = 1, #fresh, batch_size do
    local last = math.min(i + batch_size - 1, #fresh)
    for j = i, last do assert(tapes:@@put(«tape, event_key(fresh[j].id), fresh[j].value»)) end
    watermark = fresh[last].id
    assert(tapes:@@put(«tape, UPTO, watermark»))
    acked = acked + assert(events:@@pu_ack(«sub, watermark»))
  end
  return string.format("dropped %d wrote %d acked %d at %d", dropped, #fresh, acked, watermark), #fresh
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for x in line:gmatch("%S+") do f[#f + 1] = x end
  if #f > 0 then lines[#lines + 1] = f end
end
local batch_size = math.tointeger(tonumber(lines[1][2]))
local source = lines[2][2]
local out, total = {}, 0
for i = 3, #lines do
  local sub, tape = lines[i][2], lines[i][3]
  local text, wrote = drain(math.tointeger(tonumber(sub)), tape, batch_size)
  out[#out + 1] = sub .. ": " .. text
  total = total + wrote
  if wrote > 0 then
    local id, err = retried(function() return events:@@pu_publish(«source, wrote») end)
    out[#out + 1] = id and ("notified " .. id) or ("notify " .. kind(err))
  end
end
out[#out + 1] = "archived " .. total
io.write(table.concat(out, "\n"), "\n")
