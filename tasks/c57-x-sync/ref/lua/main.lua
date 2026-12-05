local ledger = require("ledger")
local liftlog = require("liftlog")

local TAG = "booked"
local POOL = "pool"
local TRIES = 3
local BATCH = 20
local PAGE = 50

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

-- Makes liftlog calls with a token, riding out the rate limit and expired
-- tokens. call returns what fn returns: a value, or nil and an error.
local Session = {}
Session.__index = Session

function Session.new(client, handle, password)
  local token, err = client:@@ll_login(«handle, password»)
  if not token then return nil, err end
  return setmetatable({ client = client, handle = handle, password = password, token = token }, Session)
end

function Session:call(fn)
  while true do
    local v, err = fn(self.token)
    if v ~= nil then return v end
    local k = kind(err)
    if k == "rate_limited" then
      local ticks = assert(self:call(function(token) return self.client:@@ll_retry_after(«token») end))
      if ticks > 0 then assert(self:call(function(token) return self.client:@@ll_wait(«token, ticks») end)) end
    elseif k == "expired" then
      self.token = assert(self.client:@@ll_login(«self.handle, self.password»))
    else
      return nil, err
    end
  end
end

-- Every item of a paged list, or nil and an error; page(token, cursor)
-- reads one page.
function Session:every(page)
  local items, cursor = {}, ""
  repeat
    local got, err = self:call(function(token) return page(token, cursor) end)
    if not got then return nil, err end
    for _, x in ipairs(got[1]) do items[#items + 1] = x end
    cursor = got[2]
  until cursor == ""
  return items
end

local site, books = liftlog.connect(), ledger.connect()
local date
local posted, found, total = 0, 0, 0
local out = {}

-- The entry's sequence number and the posts made, nil if none committed, or
-- false and the error of a failure that is not retryable.
local function post(draft, key)
  for tries = 1, TRIES do
    local seq, err = books:@@lg_post(«draft, key, date»)
    if seq then return seq, tries end
    if kind(err) ~= "retryable" then return false, err end
  end
  -- A retryable failure may hide a commit, and only the key can tell.
  local seq, err = books:@@lg_entry_by_key(«key»)
  if seq then return seq, TRIES end
  if kind(err) ~= "not_found" then error(err, 0) end
  return nil
end

local function post_load(s, account, w, load)
  local key = "train:" .. s.handle .. ":" .. w.key
  local draft = assert(books:@@lg_new_draft(«"w" .. w.id»))
  local ok, err = books:@@lg_draft_add(«draft, account, load»)
  if ok then ok, err = books:@@lg_draft_add(«draft, POOL, -load») end
  local seq, tries
  if ok then
    seq, tries = post(draft, key)
    if seq == false then ok, err = nil, tries end
  end
  if not ok or not seq then
    assert(books:@@lg_draft_discard(«draft»))
    return ok and "gave up" or kind(err)
  end
  assert(s:call(function(token) return site:@@ll_workout_tag(«token, w.id, TAG») end))
  posted, total = posted + 1, total + load
  return string.format("posted %d tries %d", seq, tries)
end

local function athlete(handle, password, first, last)
  local s, err = Session.new(site, handle, password)
  if not s then
    if kind(err) ~= "denied" then error(err, 0) end
    out[#out + 1] = handle .. ": login denied"
    return
  end
  local account = "load:" .. handle
  local exists
  exists, err = books:@@lg_account_exists(«account»)
  if exists == false then
    exists, err = books:@@lg_open_account(«account, "expense", "KGR"»)
    if exists then out[#out + 1] = handle .. ": opened " .. account end
  end
  if exists == nil then
    out[#out + 1] = handle .. ": " .. kind(err)
    return
  end
  local me = assert(s:call(function(token) return site:@@ll_whoami(«token») end))
  local listed
  listed, err = s:every(function(token, cursor)
    return site:@@ll_workouts_list(«token, me, first, last, cursor, PAGE»)
  end)
  if not listed then
    if kind(err) ~= "invalid" then error(err, 0) end
    out[#out + 1] = handle .. ": invalid"
    return
  end
  local workouts = {}
  for _, w in ipairs(listed) do
    if w.key ~= "" then workouts[#workouts + 1] = w end
  end
  if #workouts == 0 then return end
  local booked = {}
  local tagged = assert(s:every(function(token, cursor)
    return site:@@ll_workouts_tagged(«token, me, TAG, cursor, PAGE»)
  end))
  for _, w in ipairs(tagged) do booked[w.id] = true end
  local result, todo = {}, {}
  for _, w in ipairs(workouts) do
    if booked[w.id] then
      result[w.id] = "booked"
    else
      local seq, e = books:@@lg_entry_by_key(«"train:" .. handle .. ":" .. w.key»)
      if seq then
        assert(s:call(function(token) return site:@@ll_workout_tag(«token, w.id, TAG») end))
        result[w.id] = "found " .. seq
        found = found + 1
      elseif kind(e) == "invalid" then
        result[w.id] = "invalid"
      elseif kind(e) == "not_found" then
        todo[#todo + 1] = w
      else
        error(e, 0)
      end
    end
  end
  local volume, ids = {}, {}
  for _, w in ipairs(todo) do
    volume[w.id] = 0
    if w.sets > 0 then ids[#ids + 1] = w.id end
  end
  for i = 1, #ids, BATCH do
    local chunk = table.move(ids, i, math.min(i + BATCH - 1, #ids), 1, {})
    local sets = assert(s:call(function(token) return site:@@ll_sets_for_workouts(«token, chunk») end))
    for _, st in ipairs(sets) do volume[st.workout] = volume[st.workout] + st.grams * st.reps end
  end
  for _, w in ipairs(todo) do
    local load = volume[w.id] // 1000
    result[w.id] = load > 0 and post_load(s, account, w, load) or "no load"
  end
  for _, w in ipairs(workouts) do out[#out + 1] = handle .. " " .. w.key .. ": " .. result[w.id] end
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for x in line:gmatch("%S+") do f[#f + 1] = x end
  if #f > 0 then lines[#lines + 1] = f end
end
date = math.tointeger(tonumber(lines[1][2]))
for i = 2, #lines do
  local f = lines[i]
  athlete(f[2], f[3], math.tointeger(tonumber(f[4])), math.tointeger(tonumber(f[5])))
end
out[#out + 1] = string.format("posted %d found %d load %d", posted, found, total)
io.write(table.concat(out, "\n"), "\n")
