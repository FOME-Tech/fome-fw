---@meta
-- Lua API of the FOME firmware, as EmmyLua definitions for code editors.
-- The wiki's Lua function reference is generated from it: each section heading, description, @param and @return below
-- ends up on that page, as Markdown.
-- The ECU never runs this file. When you add or change a Lua function, update it here too: CI runs
-- misc/actions/check_lua_definitions.py to compare the names with the firmware.
--
-- Scripts run on Lua 5.4 with 32-bit integers and floats. Of Lua's standard libraries only `math` is loaded:
-- pairs, ipairs, type, tostring, tonumber, pcall, string.*, table.*, os.* and io.* don't exist on the ECU.
-- `print` below is FOME's own and takes one argument.

-- Sensor names, from SensorType in controllers/sensors/sensor_type.h. The ECU ignores upper and lower case, so "RPM"
-- works too. That's why any string is allowed here; an editor can check names against this list itself.
---@alias FomeSensorName
---| string
---| "Clt"
---| "Iat"
---| "Rpm"
---| "Map"
---| "Maf"
---| "AmbientTemperature"
---| "EcuInternalTemperature"
---| "OilPressure"
---| "OilTemperature"
---| "FuelPressureLow"
---| "FuelPressureHigh"
---| "FuelPressureInjector"
---| "FuelTemperature"
---| "Tps1"
---| "Tps1Primary"
---| "Tps1Secondary"
---| "Tps2"
---| "Tps2Primary"
---| "Tps2Secondary"
---| "AcceleratorPedal"
---| "AcceleratorPedalPrimary"
---| "AcceleratorPedalSecondary"
---| "DriverThrottleIntent"
---| "AuxTemp1"
---| "AuxTemp2"
---| "Lambda1"
---| "Lambda2"
---| "Lambda3"
---| "Lambda4"
---| "WastegatePosition"
---| "FuelEthanolPercent"
---| "BatteryVoltage"
---| "MainRelayVoltage"
---| "Sensor5vVoltage"
---| "VboostVoltage"
---| "BarometricPressure"
---| "FuelLevel"
---| "VehicleSpeed"
---| "WheelSpeedLF"
---| "WheelSpeedRF"
---| "WheelSpeedLR"
---| "WheelSpeedRR"
---| "TurbochargerSpeed"
---| "MapFast"
---| "MapSlow"
---| "Maf2"
---| "Map2"
---| "MapSlow2"
---| "MapFast2"
---| "CompressorDischargePressure"
---| "CompressorDischargeTemperature"
---| "ThrottleInletPressure"
---| "DetectedGear"
---| "ClutchPosition"
---| "AccelLat"
---| "AccelLon"
---| "AccelVert"
---| "YawRate"
---| "EGT1"
---| "EGT2"
---| "EGT3"
---| "EGT4"
---| "EGT5"
---| "EGT6"
---| "EGT7"
---| "EGT8"
---| "AuxAnalog1"
---| "AuxAnalog2"
---| "AuxAnalog3"
---| "AuxAnalog4"
---| "AuxAnalog5"
---| "AuxAnalog6"
---| "AuxAnalog7"
---| "AuxAnalog8"
---| "LuaGauge1"
---| "LuaGauge2"
---| "LuaGauge3"
---| "LuaGauge4"
---| "LuaGauge5"
---| "LuaGauge6"
---| "LuaGauge7"
---| "LuaGauge8"
---| "AuxLinear1"
---| "AuxLinear2"
---| "AuxLinear3"
---| "AuxLinear4"
---| "AuxSpeed1"
---| "AuxSpeed2"

---@alias FomeChannelName
---| "FuelFlow" # Fuel consumption, in grams per second
---| "AFR" # Air-fuel ratio: lambda 1 times the primary fuel's stoichiometric ratio
---| "InjectorDutyCycle" # Injector duty cycle at the current RPM, in percent
---| "InjectorPulseWidth" # Last injection pulse width, in milliseconds

---@alias FomeCanBus
---| 1 # First CAN bus
---| 2 # Second CAN bus

-- `bus` counts from 0 here (0 is the first bus), unlike the functions that take a bus, which count from 1.
-- `data` holds the received bytes, from data[1] to data[dlc].
---@alias FomeCanCallback fun(bus: integer, id: integer, dlc: integer, data: integer[])

--------------------------------------------------------------------------------
-- Functions your script defines
--------------------------------------------------------------------------------

---Define this in your script. The ECU calls it 10 times a second, or at the rate set with `setTickRate`.
function onTick() end

---Define this in your script to receive CAN frames from filters added without a callback.
---@param bus integer Bus the frame arrived on, counting from 0. `canRxAdd` and `txCan` count from 1.
---@param id integer CAN ID of the frame
---@param dlc integer Number of data bytes
---@param data integer[] Data bytes, from `data[1]` to `data[dlc]`
function onCanRx(bus, id, dlc, data) end

--------------------------------------------------------------------------------
-- Utilities
--------------------------------------------------------------------------------

---Prints one line to the ECU's log.
---@param message string|number
function print(message) end

---Sets how often the ECU calls `onTick` and handles received CAN frames. The default is 10 Hz.
---@param frequency number Rate in hertz, limited to 1 to 200
function setTickRate(frequency) end

---Puts the ECU's processor into low-power standby. Only on boards with an STM32F4 or STM32F7 processor.
function mcu_standby() end

---Calculates the SAE J1850 CRC-8 of the first bytes of `data`.
---@param data number[] Up to 8 bytes, starting at `data[1]`. A longer table is an error.
---@param length integer Number of bytes to include
---@return number crc
---@nodiscard
function crc8_j1850(data, length) end

---Finds the value at `x` on the line through (x1, y1) and (x2, y2).
---@param x1 number
---@param y1 number
---@param x2 number
---@param y2 number
---@param x number
---@return number y
---@nodiscard
function interpolate(x1, y1, x2, y2, x) end

---Finds a script table by the name set in TunerStudio.
---@param name string Upper and lower case are treated the same
---@return number|nil index Index for `table3d`, or nil if no table has that name
---@nodiscard
function findTableIndex(name) end

---Looks up an interpolated value in a script table.
---@param index number 1 to 4. Any other number reads table 1.
---@param x number
---@param y number
---@return number value
---@nodiscard
function table3d(index, x, y) end

---Finds a script curve by the name set in TunerStudio.
---@param name string Upper and lower case are treated the same
---@return number|nil index Index for `curve`, or nil if no curve has that name
---@nodiscard
function findCurveIndex(name) end

---Looks up an interpolated value in a script curve.
---@param index number 1 to 6. Any other number reads curve 1.
---@param x number
---@return number value
---@nodiscard
function curve(index, x) end

---Reads a script setting by the name set in TunerStudio.
---@param name string Upper and lower case are treated the same
---@param defaultValue number Returned if no setting has that name
---@return number value
---@nodiscard
function findSetting(name, defaultValue) end

---Reads a value kept in backup memory, which lasts for as long as the ECU has power.
---Raises an error on boards without backup memory.
---@param index integer 1 to 64. Any other index is an error.
---@return number value
---@nodiscard
function getPersistentValue(index) end

---Stores a value in backup memory, which lasts for as long as the ECU has power.
---Raises an error on boards without backup memory.
---@param index integer 1 to 64. Any other index is an error.
---@param value number
function storePersistentValue(index, value) end

---Measures elapsed time, up to about 1070 seconds (just under 18 minutes), then stays there. A new timer reads that
---maximum until its first `reset`.
---@class Timer
Timer = {}

---@return Timer
---@nodiscard
function Timer.new() end

---Starts counting from zero.
function Timer:reset() end

---@return number seconds Seconds since the last `reset`
---@nodiscard
function Timer:getElapsedSeconds() end

---A PID controller. It measures the time between `get` calls itself.
---@class Pid
Pid = {}

---@param kp number Proportional factor
---@param ki number Integral factor
---@param kd number Derivative factor
---@param min number Lowest output
---@param max number Highest output
---@return Pid
---@nodiscard
function Pid.new(kp, ki, kd, min, max) end

---Runs the controller once and returns its output.
---@param target number Value you want
---@param input number Value you have now
---@return number output
function Pid:get(target, input) end

---Sets a fixed amount to add to the output. This also resets the controller.
---@param offset number
function Pid:setOffset(offset) end

---Resets the controller.
function Pid:reset() end

--------------------------------------------------------------------------------
-- Input and output
--------------------------------------------------------------------------------

---Reads a Lua analog aux input.
---@param index integer 0 to 7: ADC #1 in TunerStudio is 0
---@return number|nil volts Volts, or nil if the input isn't configured or has failed
---@nodiscard
function getAuxAnalog(index) end

---Reads a Lua digital aux input.
---@param index integer 0 to 7: Digital #1 in TunerStudio is 0
---@return boolean|nil state nil if the index is out of range or no pin is configured
---@nodiscard
function getAuxDigital(index) end

---Reads a switch:
---
--- - 0: clutch down
--- - 1: clutch up, or the state from `setClutchUpState` if no pin is configured
--- - 2: brake pedal
--- - 3: A/C request
--- - 4: A/C pressure
---
---@param index 0|1|2|3|4
---@return boolean|nil state nil for any other index
---@nodiscard
function getDigital(index) end

---Reads the level of a processor pin, such as "PD15".
---@param name string
---@return number|nil level 0 or 1, or nil if there is no such pin
---@nodiscard
function readPin(name) end

---Starts PWM on a Lua output.
---@param index integer 0 to 7: the first Lua output in TunerStudio is 0
---@param frequency number Hertz, limited to 1 to 1000
---@param duty number 0.0 to 1.0
function startPwm(index, frequency, duty) end

---Changes the duty cycle of an output started with `startPwm`.
---@param index integer 0 to 7
---@param duty number Limited to 0.0 to 1.0
function setPwmDuty(index, duty) end

---Changes the frequency of an output started with `startPwm`.
---@param index integer 0 to 7
---@param frequency number Hertz, limited to 1 to 1000
function setPwmFreq(index, frequency) end

---Sets the value of a Lua gauge.
---@param index integer 1 to 8. Any other index is ignored.
---@param value number
function setLuaGauge(index, value) end

--------------------------------------------------------------------------------
-- Sensors
--------------------------------------------------------------------------------

---Checks whether a sensor is configured, even if its value isn't valid right now.
---@param name FomeSensorName An unknown name is an error
---@return boolean
---@nodiscard
function hasSensor(name) end

---Reads a sensor.
---@param name FomeSensorName An unknown name is an error
---@return number|nil value nil if the sensor isn't configured or has failed
---@nodiscard
function getSensor(name) end

---Reads a sensor's raw value, which is the input voltage for most analog sensors.
---@param name FomeSensorName An unknown name is an error
---@return number value 0 if there is no raw value
---@nodiscard
function getSensorRaw(name) end

---A sensor whose value comes from your script. If the script stops calling `set`, the sensor becomes invalid
---after 100 ms, or the time set with `setTimeout`.
---@class Sensor
Sensor = {}

---Creates the sensor. Raises an error if the name is unknown or that sensor already exists.
---@param name FomeSensorName
---@return Sensor
---@nodiscard
function Sensor.new(name) end

---Sets the sensor's value and restarts its timeout.
---@param value number
function Sensor:set(value) end

---Marks the sensor as redundant or not.
---@param isRedundant boolean
function Sensor:setRedundant(isRedundant) end

---Sets how long each value stays valid.
---@param timeoutMs integer Milliseconds
function Sensor:setTimeout(timeoutMs) end

---Makes the sensor invalid until the next `set`.
function Sensor:invalidate() end

--------------------------------------------------------------------------------
-- Firmware state
--------------------------------------------------------------------------------

---Reads an output channel, using its name in the firmware. An unknown name is an error.
---@param name string
---@return number value
---@nodiscard
function getOutput(name) end

---Reads a calculated value by name. An unknown name is an error.
---@param name FomeChannelName
---@return number value
---@nodiscard
function getChannel(name) end

---Reads a single-value setting, for example `getCalibration("cranking.rpm")`. An unknown name is an error.
---@param name string
---@return number value
---@nodiscard
function getCalibration(name) end

---Changes a single-value setting, for example `setCalibration("cranking.rpm", 900, false)`.
---@param name string
---@param value number
---@param needEvent? boolean true to tell the rest of the firmware that the configuration changed
function setCalibration(name, value, needEvent) end

---Returns a number that goes up each time the configuration changes.
---@return number version
---@nodiscard
function getGlobalConfigurationVersion() end

---Returns the engine's running state:
---
--- - 0: stopped
--- - 1: spinning up or cranking
--- - 2: running
---
---@return number state
---@nodiscard
function getEngineState() end

---@return number milliseconds Milliseconds since the last trigger event
---@nodiscard
function getTimeSinceTriggerEventMs() end

---Stops the engine by cutting fuel for 5 seconds.
function stopEngine() end

---Makes the ECU simulate a trigger signal, as if the engine were turning.
---@param rpm integer RPM to simulate, or less than 1 to stop
function selfStimulateRPM(rpm) end

--------------------------------------------------------------------------------
-- Fuel and ignition
-- The timing, fuel and ignition cut adjustments go back to neutral when the script is reloaded.
--------------------------------------------------------------------------------

---Adds to the ignition advance, after `setTimingMult`.
---@param angle number Crank degrees; negative retards
function setTimingAdd(angle) end

---Multiplies the ignition advance.
---@param coefficient number 1.0 for no change
function setTimingMult(coefficient) end

---Adds fuel to each injection, after `setFuelMult`.
---@param amount number Grams
function setFuelAdd(amount) end

---Multiplies the fuel of each injection.
---@param coefficient number 1.0 for no change
function setFuelMult(coefficient) end

---Cuts ignition.
---@param isDisabled boolean true to cut, false for normal operation
function setIgnDisabled(isDisabled) end

---Sets how many sparks the soft spark limiter skips. It stays set when the script is reloaded.
---@param ratio number 0.0 to 1.0. It never skips two sparks in a row, so from 0.5 up it skips every other one.
function setSparkSkipRatio(ratio) end

---Returns the cylinder air mass from an airmass model.
---@param mode? 0|1|2|3 0 speed density, 1 MAF, 2 alpha-N, 3 Lua. Leave out to use the configured one.
---@return number grams Grams, or 0 if the model has no valid result
---@nodiscard
function getAirmass(mode) end

---Sets the air mass and load used when the fuel algorithm is set to Lua.
---@param airmass number Grams per cylinder, limited to 0 to 10
---@param load number Percent, limited to 0 to 1000
function setAirmass(airmass, load) end

--------------------------------------------------------------------------------
-- Throttle and idle
-- These adjustments go back to neutral when the script is reloaded.
--------------------------------------------------------------------------------

---Adds to the electronic throttle target. Call it at least every 200 ms, or the adjustment goes back to 0.
---@param percent number Percent of wide open
function setEtbAdd(percent) end

---Turns electronic throttle control off or back on.
---@param isDisabled boolean true to turn it off
function setEtbDisabled(isDisabled) end

---Sets up the electronic throttle again, for example once a Lua sensor has started replacing a pedal sensor.
function restartEtb() end

---Adds to the open-loop idle position.
---@param amount number Percent
function setIdleAdd(amount) end

---Adds to the idle RPM target.
---@param amount number RPM
function setIdleAddRpm(amount) end

---@return number percent Current idle valve or throttle position for idle, in percent
---@nodiscard
function getIdlePosition() end

--------------------------------------------------------------------------------
-- Boost control
-- These adjustments go back to neutral when the script is reloaded.
--------------------------------------------------------------------------------

---Adds to the boost target, after `setBoostTargetMult`.
---@param value number
function setBoostTargetAdd(value) end

---Multiplies the boost target.
---@param value number 1.0 for no change
function setBoostTargetMult(value) end

---Adds to the open-loop boost duty cycle.
---@param value number Percent
function setBoostDutyAdd(value) end

--------------------------------------------------------------------------------
-- Pedals, A/C and fan
--------------------------------------------------------------------------------

---Sets the clutch up switch, for example from CAN. Only used if no Clutch Up pin is configured.
---@param isUp boolean true when the pedal is up
function setClutchUpState(isUp) end

---Returns the clutch state that FOME worked out from all the configured clutch inputs:
---
--- - 0: unknown, because there is no usable clutch input, a sensor failed, or both switches are on
--- - 1: engaged (pedal up)
--- - 2: slipping (pedal partway)
--- - 3: released (pedal on the floor)
--- - 4: engaged or slipping: only a down switch is fitted, and it isn't pressed
--- - 5: slipping or released: only an up switch is fitted, and the pedal isn't up
---
---@return integer state
---@nodiscard
function getClutchState() end

---Sets the brake pedal switch, for example from CAN. Only used if no brake pedal pin is configured and the ECU
---doesn't already get the brake state from CAN.
---@param isPressed boolean true when the pedal is pressed
function setBrakePedalState(isPressed) end

---Sets the A/C request, for example from CAN. Only used if no A/C switch is configured.
---@param isRequested boolean
function setAcRequestState(isRequested) end

---Turns the A/C off whatever else asks for it.
---@param isDisabled boolean true to force it off, false for normal operation
function setAcDisabled(isDisabled) end

---@return number milliseconds Milliseconds since the A/C request last changed
---@nodiscard
function getTimeSinceAcToggleMs() end

---@return boolean isOn State of the main fan relay output
---@nodiscard
function getFan() end

--------------------------------------------------------------------------------
-- Vehicle
--------------------------------------------------------------------------------

---@return integer gear Detected gear, or 0 if none
---@nodiscard
function getCurrentGear() end

---Returns the engine RPM at the current vehicle speed in a given gear.
---@param gear integer 1 is first gear
---@return integer rpm RPM, or 0 if there is no such gear
---@nodiscard
function getRpmInGear(gear) end

---Resets the trip odometer.
function resetOdometer() end

--------------------------------------------------------------------------------
-- CAN
--------------------------------------------------------------------------------

---Receives frames with this ID. Without a bus it listens on all of them, and without a callback the frames go to
---`onCanRx`. Up to 48 filters, shared with `canRxAddMask`.
---@param bus FomeCanBus
---@param id integer
---@param callback FomeCanCallback Called with the same values as `onCanRx`
---@overload fun(id: integer)
---@overload fun(id: integer, callback: FomeCanCallback)
---@overload fun(bus: FomeCanBus, id: integer)
function canRxAdd(bus, id, callback) end

---Receives frames where `(frame ID & mask) == id`, so `id` can't have bits that aren't in `mask`.
---Without a bus it listens on all of them, and without a callback the frames go to `onCanRx`. Up to 48 filters, shared
---with `canRxAdd`.
---@param bus FomeCanBus
---@param id integer
---@param mask integer
---@param callback FomeCanCallback Called with the same values as `onCanRx`
---@overload fun(id: integer, mask: integer)
---@overload fun(id: integer, mask: integer, callback: FomeCanCallback)
---@overload fun(bus: FomeCanBus, id: integer, mask: integer)
function canRxAddMask(bus, id, mask, callback) end

---Sends a CAN frame. The frame ends at the first empty element of `data`, so give every byte a value.
---@param bus FomeCanBus
---@param id integer Up to 0x7FF for a standard ID, or 0x1FFFFFFF for an extended one
---@param isExtended 0|1 0 for a standard ID, 1 for an extended one. true and false are errors.
---@param data number[] Up to 8 bytes, starting at `data[1]`
function txCan(bus, id, isExtended, data) end

---Turns all CAN transmission from the ECU on or off. It's on by default.
---@param isEnabled boolean
function enableCanTx(isEnabled) end
