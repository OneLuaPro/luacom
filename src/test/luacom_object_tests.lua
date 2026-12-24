-- Tests with COM objects written in Lua. They need only test.tlb next to this
-- file and no other program.
local luacom = require("luacom")

local original_abort = luacom.config.abort_on_API_error
local original_method_abort = luacom.config.abort_on_error
luacom.config.abort_on_API_error = true
luacom.config.abort_on_error = true

local directory = arg and arg[0]:match("^(.*[\\/])") or ""
local typelib_name = directory .. "test.tlb"

local function implement(methods, interface)
  return assert(luacom.ImplInterfaceFromTypelib(methods, typelib_name,
    interface or "ITest"))
end

local function collect()
  collectgarbage()
  collectgarbage()
end

local function assert_error(text, f, ...)
  local ok, message = pcall(f, ...)
  assert(not ok, "error expected: " .. text)
  assert(tostring(message):find(text, 1, true), message)
end

-- An object outlives the coroutine that created it.
local calls = 0
local object
do
  local creator = coroutine.create(function()
    object = implement {Quit = function() calls = calls + 1 end}
  end)
  assert(coroutine.resume(creator))
end
collect()
do
  local garbage = {}
  for i = 1, 1000 do
    garbage[i] = coroutine.create(print)
  end
end
object:Quit()
coroutine.wrap(function() object:Quit() end)()
assert(calls == 2)
object = nil
collect()

-- A stored method keeps its object, also in a finalizer.
local quit = implement({Quit = function() calls = calls + 1 end}).Quit
collect()
quit(nil)
assert(calls == 3)

do
  local finalized = 0
  local owner = {object = implement {Quit = function() end}}
  owner.quit = owner.object.Quit
  setmetatable(owner, {__gc = function(self)
    pcall(self.quit, self.object)
    pcall(function() return self.object.Quit end)
    finalized = finalized + 1
  end})
  owner = nil
  collect()
  assert(finalized == 1)
end

-- A released object is reported, also by a stored method.
do
  local released = implement {Quit = function() end}
  local method = released.Quit
  luacom.ReleaseComObject(released)
  assert_error("COM object has been released", method, released)
end

-- An output that stays empty is an interface pointer without an object.
do
  local converter = implement({TestIUnknown = function() end},
    "IDataConversionTest")
  local other = luacom.GetIUnknown(implement {})
  local results = table.pack(converter:TestIUnknown(other, other))
  assert(results[results.n] == nil)
end

-- Mistakes in a script are errors and do not end the program.
do
  local typelib = assert(luacom.LoadTypeLibrary(typelib_name))
  assert(typelib:GetTypeInfoCount() > 0)
  local typeinfo = assert(typelib:GetTypeInfo(0))
  for _, self in ipairs {1, "text", {}, print} do
    assert_error("self parameter", typelib.GetTypeInfoCount, self)
  end
  assert_error("self parameter", typelib.GetTypeInfoCount)
  assert_error("self parameter", typeinfo.GetTypeAttr)
  assert(typelib[true] == nil and typelib[{}] == nil)
  assert(typeinfo[true] == nil and typeinfo[{}] == nil)
end
for _, value in ipairs {true, {}, 5} do
  assert_error("Type", luacom.RoundTrip, {Type = value, Value = 1})
end

-- Percent signs in a message are not placeholders in the log.
do
  local name = os.tmpname()
  local text = "100% done %s %d %n"
  assert(luacom.StartLog(name))
  local failing = implement {Quit = function() error(text) end}
  assert_error(text, failing.Quit, failing)
  luacom.EndLog()
  local file = assert(io.open(name))
  local log = file:read("a")
  file:close()
  os.remove(name)
  assert(log:find(text, 1, true), "text not found in the log")
end

luacom.config.abort_on_API_error = original_abort
luacom.config.abort_on_error = original_method_abort

print("LuaCOM object tests passed")
