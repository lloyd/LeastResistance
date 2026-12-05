local cronicle = require("cronicle")

local ATTEMPTS = 3
local REASONS = { invalid = "invalid", not_found = "missing", blocked = "blocked", conflict = "taken",
  refused = "refused" }

local function kind(err) return err:match("^([%w_]+):") end

-- Raises a failed call's message so the batch's one handler can report it.
local function try(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function write(op, attempts)
  local k = 0
  while true do
    k = k + 1
    local v, err = op()
    if v ~= nil or kind(err) ~= "refused" or k == attempts then return try(v, err) end
  end
end

local function step(client, f, done)
  local start = try(client:@@cr_stamp(«try(client:@@cr_parse_date(«f[3]»)), try(client:@@cr_parse_time(«f[4]»))»))
  if f[1] == "book" then
    local res, length, who = f[2], math.tointeger(tonumber(f[5])), f[6]
    local id = write(function() return client:@@cr_book(«res, start, start + length, who») end, ATTEMPTS)
    done[#done + 1] = { id = id }
    return "#" .. id
  end
  local id = math.tointeger(tonumber(f[2]))
  local old = try(client:@@cr_booking(«id»)).start
  write(function() return client:@@cr_move(«id, start») end, ATTEMPTS)
  done[#done + 1] = { id = id, old = old }
  return "~" .. id
end

local function undo(client, done)
  for i = #done, 1, -1 do
    local d = done[i]
    if d.old == nil then
      try(client:@@cr_cancel(«d.id»))
    else
      write(function() return client:@@cr_move(«d.id, d.old») end, math.maxinteger)
    end
  end
end

local function batch(client, n, steps)
  local done, words = {}, {}
  for k, f in ipairs(steps) do
    local ok, word = pcall(step, client, f, done)
    if not ok then
      local reason = REASONS[kind(word)]
      if not reason then error(word, 0) end
      undo(client, done)
      return "batch " .. n .. " failed at step " .. k .. ": " .. reason
    end
    words[#words + 1] = word
  end
  return "batch " .. n .. " ok: " .. table.concat(words, " ")
end

local client = cronicle.connect()
local out, steps = {}, nil
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f == 1 and f[1] == "batch" then
    steps = {}
  elseif #f == 1 and f[1] == "end" and steps then
    out[#out + 1] = batch(client, #out + 1, steps)
    steps = nil
  elseif steps and #f > 0 then
    steps[#steps + 1] = f
  end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")
