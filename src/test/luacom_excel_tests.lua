-- The language of formulas in Excel, see luacom.config.locale in the manual.
-- Needs Microsoft Excel. No window is shown and no file is written.

local luacom = require("luacom")

if not luacom.CLSIDfromProgID("Excel.Application") then
  print("Microsoft Excel is not installed, nothing tested")
  return
end

local ENGLISH = "=ROUND(1.25,1)"

local original_locale = luacom.config.locale
local original_abort = luacom.config.abort_on_error
luacom.config.abort_on_error = true

local excel = assert(luacom.CreateObject("Excel.Application"))
excel.DisplayAlerts = false

local ok, message = pcall(function()
  local cell = excel.Workbooks:Add().Worksheets:Item(1):Range("A1")

  local function accepts(formula)
    return (pcall(function() cell.Formula = formula end))
  end

  -- The default is English, whatever the language of Windows and Excel is.
  luacom.config.locale = nil
  assert(accepts(ENGLISH), "Formula refuses an English formula")
  assert(cell.Value2 == 1.3, "wrong result of the English formula")
  assert(cell.Formula == ENGLISH, "Formula is not returned in English")

  -- Excel gives no description of this error, only a code.
  local _, refused = pcall(function() cell.Formula = "=ROUND(" end)
  local code = tostring(refused):match("Error code 0x%x+$")
  assert(code, "no error code in the message: " .. tostring(refused))
  print("Wrong formula: " .. code)

  -- FormulaLocal takes and returns the language of Excel.
  local localized = cell.FormulaLocal
  print("Formula:      " .. ENGLISH)
  print("FormulaLocal: " .. localized)
  cell.Value2 = 0
  cell.FormulaLocal = localized
  assert(cell.Value2 == 1.3, "wrong result of the local formula")

  if localized == ENGLISH then
    print("Excel is English, \"system\" is not tested")
    return
  end

  -- "system" is the behavior of older versions, for older scripts. This
  -- expects that Windows and Excel have the same language.
  assert(not accepts(localized), "Formula accepts a local formula")
  luacom.config.locale = "system"
  cell.Value2 = 0
  assert(accepts(localized), "\"system\": Formula refuses a local formula")
  assert(cell.Value2 == 1.3, "\"system\": wrong result")
end)

luacom.config.locale = nil
excel:Quit()
luacom.config.locale = original_locale
luacom.config.abort_on_error = original_abort
assert(ok, message)

print("LuaCOM Excel tests passed")
