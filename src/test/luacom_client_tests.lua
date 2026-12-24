-- Tests with a COM object written in Lua that another program uses. The other
-- program is cscript.exe of Windows, which runs the VBScript below. The object
-- is not registered, "new:" finds it as long as this script runs.
local luacom = require("luacom")

luacom.config.abort_on_API_error = true
luacom.config.abort_on_error = true

local directory = arg and arg[0]:match("^(.*[\\/])") or ""
local typelib_name = directory .. "test.tlb"

local client = [[
Dim failed, object, converter, result, a, b
failed = 0

Sub Check(good, name)
  If Not good Then
    failed = failed + 1
    WScript.Echo "FAILED: " & name & ", error " & Hex(Err.Number) & " " & _
      Err.Description
  End If
  Err.Clear
End Sub

On Error Resume Next
Set object = GetObject("new:{31E5CFC5-3F89-4F34-ADC5-C1A8E6F86C75}")
If Err.Number <> 0 Then
  WScript.Echo "FAILED: no connection to the object, error " & _
    Hex(Err.Number) & " " & Err.Description
  WScript.Quit 1
End If

' outputs arrive in the variables of the caller
Set converter = object.DataConvTest()
Check Err.Number = 0, "object as return value"
a = 2.0 : b = 0
result = converter.TestDouble(1.0, a, b)
Check Err.Number = 0 And result = 1.5 And a = 22.5 And b = 33.5, "outputs"
a = 2.0 : b = "old text"
converter.TestDouble 1.0, a, b
Check Err.Number = 0 And a = 22.5 And b = 33.5, "outputs without result"
a = "b" : b = "old text"
result = converter.TestBSTR("a", a, b)
Check Err.Number = 0 And result = "result" And a = "ab" And b = "out", "texts"

' constants have no place for an output
result = converter.TestDouble(1.0, 2.0, 3.0)
Check Err.Number = 0 And result = 1.5, "constants as outputs"

' a function that fails runs once and its message arrives
result = object.Children()
Check InStr(Err.Description, "stop here") > 0, "error message"

' properties: value, function, table with an index
Check object.prop1 = 7.5 And Err.Number = 0, "property"
Check object.prop1(2) = 7.5 And Err.Number = 0, "property, index ignored"
Check object.prop2(3, 4) = 34 And Err.Number = 0, "property with parameters"

' number of arguments
object.Test_vararg 1, "two", 3.5
Check Err.Number = 0, "variable number of arguments"
object.ShowDialog 1
Check Err.Number = 450, "too many arguments"

' report the result, a property put
object.prop1 = failed
object.HideDialog
]]

local calls = {}
local received
local done = false

local converter = assert(luacom.ImplInterfaceFromTypelib({
  TestDouble = function(_, a, b)
    assert(a == 1 and b == 2)
    return 1.5, 22.5, 33.5
  end,
  TestBSTR = function(_, a, b)
    return "result", a .. b, "out"
  end
}, typelib_name, "IDataConversionTest"))

local methods = {
  DataConvTest = function() return converter end,
  Children = function()
    calls.Children = (calls.Children or 0) + 1
    error("stop here")
  end,
  ShowDialog = function() calls.ShowDialog = true end,
  prop1 = 7.5,
  prop2 = function(_, a, b) return a * 10 + b end,
  Test_vararg = function(_, ...) received = table.pack(...) end,
  HideDialog = function() done = true end
}
local object = assert(luacom.ImplInterfaceFromTypelib(methods, typelib_name,
  "ITest", "Test"))

local name = os.tmpname() .. ".vbs"
local file = assert(io.open(name, "w"))
file:write(client)
file:close()

local cookie = assert(luacom.ExposeObject(object))
print("Waiting for cscript.exe, stop with Ctrl+C if it reports a problem")
io.stdout:flush()
os.execute('start "" /b cscript.exe //nologo "' .. name .. '"')

-- The function runs after every message, an error ends the loop.
local _, reason = pcall(luacom.StartMessageLoop, function(marker)
  assert(marker == "marker")
  if done then
    error("client has finished")
  end
end, "marker")
assert(tostring(reason):find("client has finished", 1, true), reason)

luacom.RevokeObject(cookie)
os.remove(name)

assert(calls.Children == 1, "a failing function ran more than once")
assert(not calls.ShowDialog, "a call with too many arguments arrived")
assert(received and received.n == 3 and received[1] == 1 and
  received[2] == "two" and received[3] == 3.5)
assert(methods.prop1 == 0, "the client reports failures")

print("LuaCOM client tests passed")
