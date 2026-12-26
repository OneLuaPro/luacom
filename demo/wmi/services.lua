-- services.lua
--
-- Lists and controls Windows services with WMI (class Win32_Service).
--
--   lua services.lua                     lists all services
--   lua services.lua <name>              shows one service
--   lua services.lua <name> start        starts it
--   lua services.lua <name> stop         stops it
--   lua services.lua <name> automatic    starts it together with Windows
--   lua services.lua <name> manual       starts it only on request
--   lua services.lua <name> disabled     forbids to start it
--
-- <name> is the short name in the first column of the list. Everybody can
-- read the services, but only an administrator can change most of them.
--
-- The properties of WMI objects are not part of the type information.
-- They must be read with a method call: service:State(), not service.State.

local luacom = require "luacom"
local system = require "system"         -- luasystem, for sleep()

local TIMEOUT = 30                      -- s
local FORMAT = "%-40s %-13s %-9s %6d  %s"

-- The most frequent results of the methods. Microsoft documents all of them
-- with the methods of the class Win32_Service.
local RESULTS = {
   [2] = "access denied, administrator rights are necessary",
   [3] = "other running services depend on this service",
   [5] = "not possible in the current state of the service",
   [7] = "the service did not answer in time",
   [10] = "the service is already running",
   [14] = "the service is disabled",
}

local START_MODES = {
   automatic = "Automatic", manual = "Manual", disabled = "Disabled",
}

local wmi = assert(luacom.GetObject [[winmgmts:\\.\root\cimv2]],
                   "WMI is not available")

local function quit(message)
   io.stderr:write("services.lua: ", message, "\n")
   os.exit(1)
end

-- Returns the current state of a service as a new object.
local function getService(name)
   local ok, service = pcall(function()
      return wmi:Get(('Win32_Service.Name="%s"'):format(name))
   end)
   if not ok then quit("cannot find the service " .. name) end
   return service
end

local function show(service)
   print(FORMAT:format(service:Name(), service:State(), service:StartMode(),
                       service:ProcessId(), service:DisplayName()))
end

-- A method that fails returns a number and raises no Lua error.
local function check(result)
   if result ~= 0 then
      quit(RESULTS[result] or "error " .. tostring(result))
   end
end

-- The result 0 means only that Windows has accepted the request. An object
-- keeps the state of the moment when it was read, so the service is read
-- again until it has the new state.
local function waitFor(name, state)
   local deadline = system.monotime() + TIMEOUT
   while getService(name):State() ~= state do
      if system.monotime() > deadline then
         quit(("the service is not in the state %s after %d s")
              :format(state, TIMEOUT))
      end
      system.sleep(0.2)
   end
end

local name, action = ...

if not name then
   local services = wmi:ExecQuery "SELECT * FROM Win32_Service"
   for _, service in luacom.pairs(services) do show(service) end
   return
end

if action == "start" then
   check((getService(name):StartService()))
   waitFor(name, "Running")
elseif action == "stop" then
   check((getService(name):StopService()))
   waitFor(name, "Stopped")
elseif START_MODES[action] then
   -- LuaCOM also returns the parameters, only the first value is the result
   check((getService(name):ChangeStartMode(START_MODES[action])))
elseif action then
   quit("unknown action " .. action)
end
show(getService(name))
