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

-- A method with a variable number of parameters receives every argument.
do
  local received
  local vararg = implement {Test_vararg = function(_, ...)
    received = table.pack(...)
  end}
  local arguments = {{1, 2}, "text", 2.5, true}
  for i = 5, 300 do
    arguments[i] = i
  end
  vararg:Test_vararg(table.unpack(arguments))
  assert(received.n == 300 and received[1][2] == 2)
  assert(received[2] == "text" and received[3] == 2.5)
  assert(received[4] == true and received[300] == 300)
  vararg:Test_vararg({7})
  assert(received.n == 1 and received[1][1] == 7)
end

-- Error codes have 32 bits and can be written with or without a sign. They
-- come back in a form that can be passed on.
do
  local received
  local vararg = implement {Test_vararg = function(_, ...)
    received = table.pack(...)
  end}
  local original_variants = luacom.TableVariants
  luacom.TableVariants = true
  for _, code in ipairs {0x80020004, -2147352572, 5, 0} do
    vararg:Test_vararg({Type = "error", Value = code}, {Type = "empty"})
    local value = received[1]
    assert(value.Type == "error" and received[2].Type == "empty")
    assert(value.Value % 0x100000000 == code % 0x100000000)
    vararg:Test_vararg(value)
    assert(received[1].Value == value.Value)
  end
  luacom.TableVariants = original_variants
end

-- Optional parameters arrive, also without the attribute "in".
do
  local received
  local optional = implement({test_optional = function(_, ...)
    received = table.pack(...)
    return 1
  end}, "ITest1")
  assert(optional:test_optional(3, 4, "text") == 1)
  assert(received[1] == 3 and received[2] == 4 and received[3] == "text")
  assert(optional:test_optional(3) == 1)
  assert(received[1] == 3 and received[2] == nil and received[3] == nil)
end

-- Return value and outputs are released after the call.
do
  local alive = setmetatable({}, {__mode = "k"})
  local function new()
    local methods = {Quit = function() end}
    alive[methods] = true
    return implement(methods)
  end
  local source = implement {prop1 = new, Children = new}
  local converter = implement({
    TestIDispatch = function() return new(), new(), new() end
  }, "IDataConversionTest")
  for _ = 1, 10 do
    assert(source.prop1 and source:Children())
    assert(select("#", converter:TestIDispatch(source, source)) == 3)
  end
  collect()
  assert(next(alive) == nil, "an object was not released")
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

-- Names and paths can have characters outside of ASCII.
do
  local source = assert(io.open(typelib_name, "rb"))
  local name = os.tmpname() .. "-\195\156mlaut.tlb"
  local target = assert(io.open(name, "wb"))
  target:write(source:read("a"))
  target:close()
  source:close()
  local typelib = assert(luacom.LoadTypeLibrary(name))
  assert(typelib:GetTypeInfoCount() > 0)
  typelib = nil
  collect()
  os.remove(name)
  local named = implement {Quit = function() end}
  assert(luacom.isMember(named, "Quit"))
  assert(not luacom.isMember(named, "Gr\195\182\195\159e"))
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
