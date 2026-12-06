-- A small text adventure: reads a world, then plays the commands that follow.

local DIRECTIONS = { "north", "south", "east", "west", "up", "down" }
local IS_DIRECTION = {}
for _, d in ipairs(DIRECTIONS) do
  IS_DIRECTION[d] = true
end
local DEFAULT_CAPACITY = 10
local UNDO_DEPTH = 10

-- A failed command travels through error() as a table, so it can be told apart from bugs.
local function fail(message)
  error({ message = message }, 0)
end

local function words_of(line)
  local words = {}
  for word in line:gmatch("%S+") do
    words[#words + 1] = word
  end
  return words
end

local function by_id(a, b)
  return a.id < b.id
end

local function sorted_items(items)
  local copy = table.move(items, 1, #items, 1, {})
  table.sort(copy, by_id)
  return copy
end

-- Rooms, containers and the player are places: each has an items list. Every item
-- has a place field pointing back at the place that lists it.
local Item = {}
Item.__index = Item

function Item.new(id, place)
  return setmetatable({
    id = id,
    place = place,
    weight = 1,
    points = 0,
    container = false,
    open = true,
    fixed = false,
    light = false,
    lit = false,
    taken = false,
    items = {},
  }, Item)
end

function Item:total_weight()
  local total = self.weight
  for _, inner in ipairs(self.items) do
    total = total + inner:total_weight()
  end
  return total
end

-- The containers around this item, innermost first, and the room or player beyond them.
function Item:outer()
  local around, place = {}, self.place
  while getmetatable(place) == Item do
    around[#around + 1] = place
    place = place.place
  end
  return around, place
end

local show_all

function Item:show()
  local text = self.id .. (self.lit and "(lit)" or "")
  if self.container and self.open then
    text = text .. "[" .. show_all(self.items) .. "]"
  end
  return text
end

show_all = function(items)
  local parts = {}
  for _, item in ipairs(sorted_items(items)) do
    parts[#parts + 1] = item:show()
  end
  return table.concat(parts, ", ")
end

local function move_item(item, place)
  local from = item.place.items
  for i, other in ipairs(from) do
    if other == item then
      table.remove(from, i)
      break
    end
  end
  place.items[#place.items + 1] = item
  item.place = place
end

-- Copies a graph of tables. The memo maps each original table to its copy, so links
-- between tables (an item's place and that place's items list point at each other)
-- lead into the copy, cycles end, and metatables carry over.
local function deep_copy(value, memo)
  if type(value) ~= "table" then
    return value
  end
  if memo[value] then
    return memo[value]
  end
  local copy = {}
  memo[value] = copy
  for k, v in pairs(value) do
    copy[deep_copy(k, memo)] = deep_copy(v, memo)
  end
  return setmetatable(copy, getmetatable(value))
end

-- Rooms, items and the player are copied together, with one memo, so they keep pointing at each other.
local function copy_state(state)
  return deep_copy({ rooms = state.rooms, items = state.items, player = state.player }, {})
end

local Game = {}
Game.__index = Game

function Game.new(world)
  local game = setmetatable({ rooms = {}, items = {}, out = {}, slots = {}, history = {} }, Game)
  local start, capacity = nil, DEFAULT_CAPACITY
  for _, line in ipairs(world) do
    local w = words_of(line)
    local kind = w[1]
    if kind == "room" then
      game.rooms[w[2]] = {
        id = w[2],
        title = table.concat(w, " ", 3),
        dark = false,
        points = 0,
        visited = false,
        exits = {},
        -- Each locked exit maps to the id of the item that unlocks it.
        locked = {},
        items = {},
      }
    elseif kind == "dark" then
      game.rooms[w[2]].dark = true
    elseif kind == "points" then
      game.rooms[w[2]].points = math.tointeger(w[3])
    elseif kind == "exit" then
      game.rooms[w[2]].exits[w[3]] = w[4]
    elseif kind == "door" then
      game.rooms[w[2]].locked[w[3]] = w[4]
    elseif kind == "item" then
      game:define_item(w)
    elseif kind == "start" then
      start = w[2]
    elseif kind == "capacity" then
      capacity = math.tointeger(w[2])
    end
  end
  local room = game.rooms[start]
  room.visited = true
  game.player = { room = room, capacity = capacity, score = 0, moves = 0, items = {} }
  return game
end

function Game:define_item(w)
  local place = self.items[w[3]] or self.rooms[w[3]]
  local item = Item.new(w[2], place)
  for i = 4, #w do
    local name, value = w[i]:match("^(%a+)=(%d+)$")
    if name == "weight" then
      item.weight = math.tointeger(value)
    elseif name == "points" then
      item.points = math.tointeger(value)
    elseif name == "fuel" then
      item.fuel = math.tointeger(value)
    elseif w[i] == "container" or w[i] == "fixed" or w[i] == "light" then
      item[w[i]] = true
    elseif w[i] == "closed" then
      item.open = false
    end
  end
  place.items[#place.items + 1] = item
  self.items[item.id] = item
end

function Game:load(state)
  self.rooms, self.items, self.player = state.rooms, state.items, state.player
end

function Game:record(state)
  local history = self.history
  history[#history + 1] = state
  if #history > UNDO_DEPTH then
    table.remove(history, 1)
  end
end

function Game:emit(fmt, ...)
  self.out[#self.out + 1] = string.format(fmt, ...)
end

function Game:carried(item)
  local _, place = item:outer()
  return place == self.player
end

-- Every container around the item is open and it is with the player or in the player's room.
function Game:present(item)
  local around, place = item:outer()
  for _, c in ipairs(around) do
    if not c.open then
      return false
    end
  end
  return place == self.player or place == self.player.room
end

function Game:room_lit()
  if not self.player.room.dark then
    return true
  end
  for _, item in pairs(self.items) do
    if item.lit and self:present(item) then
      return true
    end
  end
  return false
end

function Game:reachable(id)
  local item = self.items[id]
  if not item or not self:present(item) or (not self:carried(item) and not self:room_lit()) then
    fail("no such item")
  end
  return item
end

function Game:carried_weight()
  local total = 0
  for _, item in ipairs(self.player.items) do
    total = total + item:total_weight()
  end
  return total
end

function Game:in_inventory(id)
  local item = self.items[id]
  if not item or item.place ~= self.player then
    fail("not carried")
  end
  return item
end

function Game:container(id)
  local item = self:reachable(id)
  if not item.container then
    fail("not a container")
  end
  return item
end

function Game:lamp(id)
  local item = self:reachable(id)
  if not item.light then
    fail("not a light")
  end
  return item
end

function Game:look()
  if not self:room_lit() then
    self:emit("it is dark")
    return
  end
  local room = self.player.room
  local exits = {}
  for _, d in ipairs(DIRECTIONS) do
    if room.exits[d] then
      exits[#exits + 1] = d .. (room.locked[d] and "*" or "")
    end
  end
  self:emit("%s", room.title)
  self:emit("exits: %s", #exits > 0 and table.concat(exits, " ") or "none")
  self:emit("items: %s", #room.items > 0 and show_all(room.items) or "none")
end

function Game:pass_turn()
  self.player.moves = self.player.moves + 1
  local all = {}
  for _, item in pairs(self.items) do
    all[#all + 1] = item
  end
  for _, item in ipairs(sorted_items(all)) do
    if item.lit and item.fuel then
      item.fuel = item.fuel - 1
      if item.fuel == 0 then
        item.lit = false
        self:emit("%s goes out", item.id)
      end
    end
  end
end

-- Each command takes the game and its arguments and returns whether a turn passes.
local commands = {}

commands.look = { arity = 0, run = function(g)
  g:look()
  return false
end }

commands.go = { arity = 1, run = function(g, direction)
  local room = g.player.room
  if not room.exits[direction] then
    fail("no exit")
  end
  if room.locked[direction] then
    fail("locked")
  end
  local next_room = g.rooms[room.exits[direction]]
  g.player.room = next_room
  if not next_room.visited then
    next_room.visited = true
    g.player.score = g.player.score + next_room.points
  end
  g:look()
  return true
end }

commands.take = { arity = 1, run = function(g, id)
  local item = g:reachable(id)
  if item.place == g.player then
    fail("already carried")
  end
  if item.fixed then
    fail("fixed")
  end
  if not g:carried(item) and g:carried_weight() + item:total_weight() > g.player.capacity then
    fail("too heavy")
  end
  move_item(item, g.player)
  if not item.taken then
    item.taken = true
    g.player.score = g.player.score + item.points
  end
  g:emit("taken %s", item.id)
  return true
end }

commands.drop = { arity = 1, run = function(g, id)
  local items
  if id == "all" then
    items = sorted_items(g.player.items)
    if #items == 0 then
      fail("not carried")
    end
  else
    items = { g:in_inventory(id) }
  end
  for _, item in ipairs(items) do
    move_item(item, g.player.room)
    g:emit("dropped %s", item.id)
  end
  return true
end }

commands.examine = { arity = 1, run = function(g, id)
  local item = g:reachable(id)
  local parts = { item.id, "weight=" .. item:total_weight() }
  if item.container then
    parts[#parts + 1] = item.open and "open" or "closed"
  end
  if item.light then
    parts[#parts + 1] = item.lit and "lit" or "unlit"
  end
  if item.fuel then
    parts[#parts + 1] = "fuel=" .. item.fuel
  end
  if item.fixed then
    parts[#parts + 1] = "fixed"
  end
  g:emit("%s", table.concat(parts, " "))
  return false
end }

commands.put = { arity = 3, run = function(g, id, word, target_id)
  if word ~= "in" then
    fail("unknown command")
  end
  local item = g:in_inventory(id)
  local target = g:container(target_id)
  if not target.open then
    fail("closed")
  end
  local around = target:outer()
  around[#around + 1] = target
  for _, c in ipairs(around) do
    if c == item then
      fail("impossible")
    end
  end
  move_item(item, target)
  g:emit("done")
  return true
end }

local function opener(open)
  return { arity = 1, run = function(g, id)
    local item = g:container(id)
    if item.open == open then
      fail(open and "already open" or "already closed")
    end
    item.open = open
    g:emit("%s %s", open and "opened" or "closed", item.id)
    return true
  end }
end

commands.open = opener(true)
commands.close = opener(false)

commands.unlock = { arity = 1, run = function(g, direction)
  local room = g.player.room
  if not room.exits[direction] then
    fail("no exit")
  end
  local key = room.locked[direction]
  if not key then
    fail("not locked")
  end
  if not g:carried(g.items[key]) then
    fail("no key")
  end
  room.locked[direction] = nil
  g:emit("unlocked %s", direction)
  return true
end }

commands.light = { arity = 1, run = function(g, id)
  local item = g:lamp(id)
  if item.lit then
    fail("already lit")
  end
  if item.fuel == 0 then
    fail("no fuel")
  end
  item.lit = true
  g:emit("lit %s", item.id)
  return true
end }

commands.extinguish = { arity = 1, run = function(g, id)
  local item = g:lamp(id)
  if not item.lit then
    fail("not lit")
  end
  item.lit = false
  g:emit("extinguished %s", item.id)
  return true
end }

commands.wait = { arity = 0, run = function(g)
  g:emit("time passes")
  return true
end }

commands.inventory = { arity = 0, run = function(g)
  local items = g.player.items
  local listing = #items > 0 and show_all(items) or "nothing"
  g:emit("carrying: %s weight=%d/%d", listing, g:carried_weight(), g.player.capacity)
  return false
end }

commands.score = { arity = 0, run = function(g)
  g:emit("score %d moves %d", g.player.score, g.player.moves)
  return false
end }

local function slot(name)
  if #name > 12 or not name:match("^[%l%d]+$") then
    fail("unknown command")
  end
  return name
end

commands.save = { arity = 1, keeps_history = true, run = function(g, name)
  g.slots[slot(name)] = copy_state(g)
  g:emit("saved %s", name)
  return false
end }

commands.restore = { arity = 1, keeps_history = true, run = function(g, name)
  local saved = g.slots[slot(name)]
  if not saved then
    fail("no such save")
  end
  g:record(copy_state(g))
  -- The slot keeps its own copy, so it can be restored again later.
  g:load(copy_state(saved))
  g:emit("restored %s", name)
  g:look()
  return false
end }

commands.undo = { arity = 0, keeps_history = true, run = function(g)
  local previous = table.remove(g.history)
  if not previous then
    fail("nothing to undo")
  end
  g:load(previous)
  g:emit("undone")
  g:look()
  return false
end }

commands.saves = { arity = 0, keeps_history = true, run = function(g)
  local names = {}
  for name in pairs(g.slots) do
    names[#names + 1] = name
  end
  table.sort(names)
  for i, name in ipairs(names) do
    names[i] = string.format("%s(%d)", name, g.slots[name].player.moves)
  end
  g:emit("saves: %s", #names > 0 and table.concat(names, ", ") or "none")
  return false
end }

function Game:play(line)
  local words = words_of(line)
  if #words == 0 then
    return
  end
  if #words == 1 and IS_DIRECTION[words[1]] then
    words = { "go", words[1] }
  end
  local command = commands[words[1]]
  local before
  local ok, result = pcall(function()
    if not command or command.arity ~= #words - 1 then
      fail("unknown command")
    end
    if not command.keeps_history then
      before = copy_state(self)
    end
    return command.run(self, table.unpack(words, 2))
  end)
  if not ok then
    if type(result) ~= "table" then
      error(result, 0)
    end
    self:emit("error: %s", result.message)
  elseif result then
    self:record(before)
    self:pass_turn()
  end
end

local function main()
  local input = io.read("a")
  local lines = {}
  -- A final newline ends the last line rather than starting another.
  for line in input:gmatch("([^\n]*)\n") do
    lines[#lines + 1] = line
  end
  local tail = input:match("[^\n]*$")
  if tail ~= "" then
    lines[#lines + 1] = tail
  end
  local split = #lines + 1
  for i, line in ipairs(lines) do
    if line == "%%" then
      split = i
      break
    end
  end
  local game = Game.new(table.move(lines, 1, split - 1, 1, {}))
  for i = split + 1, #lines do
    game:play(lines[i])
  end
  game:emit("final score %d moves %d", game.player.score, game.player.moves)
  io.write(table.concat(game.out, "\n"), "\n")
end

main()
