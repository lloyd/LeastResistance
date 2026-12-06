local cronicle = require("cronicle")
local ledger = require("ledger")
local liftlog = require("liftlog")

local PAGE = 50
local BATCH = 50
local BOOKINGS = 20
local TRIES = 3
local INCOME = "income:camp"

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

-- Every item of a paged list; page(token, cursor) reads one page.
function Session:every(page)
  local items, cursor = {}, ""
  repeat
    local got = assert(self:call(function(token) return page(token, cursor) end))
    for _, x in ipairs(got[1]) do items[#items + 1] = x end
    cursor = got[2]
  until cursor == ""
  return items
end

local site, cal, books = liftlog.connect(), cronicle.connect(), ledger.connect()
local cfg = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for x in line:gmatch("%S+") do f[#f + 1] = x end
  if #f > 0 then cfg[f[1]] = { table.unpack(f, 2) } end
end

local camp, currency = cfg.camp[1], cfg.camp[3]
local date = math.tointeger(tonumber(cfg.camp[2]))
local days = math.tointeger(tonumber(cfg.days[1]))
local length = math.tointeger(tonumber(cfg.length[1]))
local threshold = math.tointeger(tonumber(cfg.cutoff[2]))
local tracks = {}
for _, level in ipairs({ "heavy", "light" }) do
  local t = cfg[level]
  tracks[level] = { resource = t[1], sessions = math.tointeger(tonumber(t[2])), fee = math.tointeger(tonumber(t[3])) }
end
local s, exercise, first
local attendees = {}
local billed, booked, total = 0, 0, 0

-- Logs in and resolves the club, the lift and the first day; the line to
-- print when one of them fails, else nil.
local function setup()
  local err
  s, err = Session.new(site, cfg.coach[1], cfg.coach[2])
  if not s then return "coach: " .. kind(err) end
  local me = assert(s:call(function(token) return site:@@ll_whoami(«token») end))
  local club
  club, err = s:call(function(token) return site:@@ll_club_find(«token, cfg.club[1]») end)
  if not club then return "club: " .. kind(err) end
  local lift
  lift, err = s:call(function(token) return site:@@ll_exercise_find(«token, cfg.cutoff[1]») end)
  if not lift then return "lift: " .. kind(err) end
  exercise = lift.id
  local day
  day, err = cal:@@cr_parse_date(«cfg.start[1]»)
  if day then first, err = cal:@@cr_day_number(«day») end
  if not first then return "start: " .. kind(err) end
  local members = s:every(function(token, cursor) return site:@@ll_club_members(«token, club.id, cursor, PAGE») end)
  local ids = {}
  for _, m in ipairs(members) do
    if m.athlete ~= me then ids[#ids + 1] = m.athlete end
  end
  for i = 1, #ids, BATCH do
    local chunk = { table.unpack(ids, i, math.min(i + BATCH - 1, #ids)) }
    local got = assert(s:call(function(token) return site:@@ll_athletes_get_many(«token, chunk») end))
    for _, a in ipairs(got) do attendees[#attendees + 1] = a end
  end
  return nil
end

-- Every camp booking on the track's resource, read once per run; nil when
-- the read failed (track.failure says how).
local function held(track)
  if track.held == nil and track.failure == nil then
    local since, till = first * 1000, (first + days) * 1000
    local all = {}
    while true do
      local page, err = cal:@@cr_bookings(«track.resource, since, till, BOOKINGS»)
      if not page then
        track.failure = kind(err)
        return nil
      end
      for _, b in ipairs(page) do all[#all + 1] = b end
      if #page < BOOKINGS then break end
      since = page[#page].start + 1
    end
    track.held = all
  end
  return track.held
end

-- Books the next session at or after since: its id and start, or nil and
-- the kind of the failure.
local function book_one(track, handle, since)
  local start, err = cal:@@cr_first_fit(«track.resource, since, length»)
  if not start then
    local k = kind(err)
    return nil, k == "not_found" and "full" or k
  end
  if start // 1000 >= first + days then return nil, "full" end
  local stop = start + length
  local refused = 0
  while true do
    local id
    id, err = cal:@@cr_book(«track.resource, start, stop, handle»)
    if id then return { id = id, start = start } end
    local k = kind(err)
    if k ~= "refused" then return nil, k end
    refused = refused + 1
    if refused == TRIES then return nil, k end
  end
end

-- Books sessions until the athlete holds the track's count; the kind of the
-- failure that stopped it, or nil.
local function book(track, handle, mine)
  local since = first * 1000
  if #mine > 0 then since = (mine[#mine].start // 1000 + 1) * 1000 end
  while #mine < track.sessions do
    local got, why = book_one(track, handle, since)
    if not got then return why end
    mine[#mine + 1] = got
    since = (got.start // 1000 + 1) * 1000
  end
  return nil
end

local function release(mine)
  for _, b in ipairs(mine) do assert(cal:@@cr_cancel(«b.id»)) end
end

-- The entry's sequence number, or nil and the kind of the failure.
local function bill(account, key, amount)
  local draft = assert(books:@@lg_new_draft(«"camp"»))
  local why = "retryable"
  local ok, err = books:@@lg_draft_add(«draft, account, amount»)
  if ok then ok, err = books:@@lg_draft_add(«draft, INCOME, -amount») end
  if ok then
    for _ = 1, TRIES do
      local seq
      seq, err = books:@@lg_post(«draft, key, date»)
      if seq then return seq end
      if kind(err) ~= "retryable" then break end
    end
    if kind(err) == "retryable" then
      -- A retryable failure may hide a commit, and only the key can tell.
      local seq, e = books:@@lg_entry_by_key(«key»)
      if seq then return seq end
      if kind(e) ~= "not_found" then error(e, 0) end
    else
      why = kind(err)
    end
  else
    why = kind(err)
  end
  assert(books:@@lg_draft_discard(«draft»))
  return nil, why
end

local function athlete(a)
  local key = "camp:" .. camp .. ":" .. a.handle
  local seq, err = books:@@lg_entry_by_key(«key»)
  if seq then return "billed " .. seq end
  if kind(err) ~= "not_found" then return kind(err) end
  local level = "light"
  local record
  record, err = s:call(function(token) return site:@@ll_record_find(«token, a.id, exercise») end)
  if record then
    if record.grams >= threshold then level = "heavy" end
  elseif kind(err) == "denied" then
    return "hidden"
  elseif kind(err) ~= "not_found" then
    error(err, 0)
  end
  local track = tracks[level]
  local account = "receivable:" .. a.handle
  local exists
  exists, err = books:@@lg_account_exists(«account»)
  if exists == false then exists, err = books:@@lg_open_account(«account, "asset", currency») end
  if exists == nil then return kind(err) end
  local all = held(track)
  if not all then return "unbooked " .. track.failure end
  local mine = {}
  for _, b in ipairs(all) do
    if b.who == a.handle then mine[#mine + 1] = { id = b.id, start = b.start } end
  end
  local before = #mine
  local why = book(track, a.handle, mine)
  if why then
    release(mine)
    return "unbooked " .. why
  end
  local amount = track.sessions * track.fee
  seq, why = bill(account, key, amount)
  if not seq then
    release(mine)
    return "unbilled " .. why
  end
  billed, booked, total = billed + 1, booked + #mine - before, total + amount
  local ids = {}
  for _, b in ipairs(mine) do ids[#ids + 1] = tostring(b.id) end
  return string.format("%s billed %d sessions %s", level, seq, table.concat(ids, " "))
end

local failed = setup()
if failed then
  io.write(failed, "\n")
  return
end
local out = {}
for _, a in ipairs(attendees) do out[#out + 1] = a.handle .. ": " .. athlete(a) end
out[#out + 1] = string.format("camp %s billed %d sessions %d total %d", camp, billed, booked, total)
io.write(table.concat(out, "\n"), "\n")
