-- HW CI OBD2: a scan tool on CAN2, asking the ECU's OBD2 responder (obd2.cpp) on CAN1. Requests go to 0x7DF, one
-- at a time, and each reply (0x7E8) is checked against the ECU's own sensor reading where there is one. Each check
-- needs GOOD_REPLIES good replies; RPM only counts while the engine turns, which Obd2Test starts after boot.
-- The verdict is printed once a second.

local GOOD_REPLIES = 3
local REPLY_TIMEOUT_TICKS = 10 -- 0.5 s
local TIMEOUT_TICKS = 600 -- 30 s at 20 Hz
local MIN_RPM = 500

local function sensorOrZero(name)
	local value = getSensor(name)
	if value == nil then
		return 0
	end
	return value
end

-- bytes 1.. of the reply must be these
local function expectBytes(data, expected)
	for i = 1, #expected do
		if data[i] ~= expected[i] then
			return "byte " .. i .. " is " .. data[i] .. ", expected " .. expected[i]
		end
	end
	return nil
end

local function expectNear(name, actual, expected, tolerance)
	if math.abs(actual - expected) > tolerance then
		return name .. " " .. actual .. ", ECU reads " .. expected
	end
	return nil
end

-- Mode 01 reply header: length (2 + data bytes), 0x41, PID
local function header(data, pid, dataBytes)
	return expectBytes(data, { 2 + dataBytes, 0x41, pid })
end

-- check(data) returns an error, or nil and whether this reply counts towards GOOD_REPLIES
local checks = {
	{
		name = "supported PIDs 01-20",
		request = { 0x02, 0x01, 0x00 },
		-- obd2.cpp's list: 01 03 04 05 06 08 0B 0C 0D 0E 0F 11, PID n is bit 32 - n
		check = function(data)
			return expectBytes(data, { 0x06, 0x41, 0x00, 0xBD, 0x3E, 0x80, 0x00 }), true
		end,
	},
	{
		name = "RPM",
		request = { 0x02, 0x01, 0x0C },
		check = function(data)
			local err = header(data, 0x0C, 2)
			if err then
				return err
			end
			local rpm = sensorOrZero("Rpm")
			return expectNear("RPM", (data[4] * 256 + data[5]) / 4, rpm, 50 + rpm * 0.05), rpm > MIN_RPM
		end,
	},
	{
		name = "coolant temperature",
		request = { 0x02, 0x01, 0x05 },
		check = function(data)
			local err = header(data, 0x05, 1)
			if err then
				return err
			end
			return expectNear("CLT", data[4] - 40, sensorOrZero("Clt"), 1), true
		end,
	},
	{
		name = "vehicle speed",
		request = { 0x02, 0x01, 0x0D },
		check = function(data)
			local err = header(data, 0x0D, 1)
			if err then
				return err
			end
			return expectNear("speed", data[4], sensorOrZero("VehicleSpeed"), 1), true
		end,
	},
	{
		name = "control module voltage",
		request = { 0x02, 0x01, 0x42 },
		check = function(data)
			local err = header(data, 0x42, 2)
			if err then
				return err
			end
			return expectNear("voltage", (data[4] * 256 + data[5]) / 1000, sensorOrZero("BatteryVoltage"), 0.3), true
		end,
	},
	{
		name = "pending DTCs",
		request = { 0x01, 0x07 },
		-- FOME keeps no pending codes: always "none"
		check = function(data)
			return expectBytes(data, { 0x02, 0x47, 0x00 }), true
		end,
	},
}

for i = 1, #checks do
	checks[i].good = 0
	checks[i].last = "no reply yet"
end

local current = 1
local waitingTicks = nil -- ticks since the current request went out, nil when none is outstanding
local reply = nil
local ticks = 0
local verdict = nil

canRxAdd(2, 0x7E8)

function onCanRx(bus, id, dlc, data)
	if bus ~= 1 then
		checks[current].last = "reply on bus index " .. bus
		return
	end
	reply = data
end

local function send(check)
	local frame = { 0, 0, 0, 0, 0, 0, 0, 0 }
	for i = 1, #check.request do
		frame[i] = check.request[i]
	end
	reply = nil
	txCan(2, 0x7DF, 0, frame)
	waitingTicks = 0
end

local function summary()
	local s = ""
	for i = 1, #checks do
		s = s .. "; " .. checks[i].name .. " " .. checks[i].good .. "/" .. GOOD_REPLIES
		if checks[i].good < GOOD_REPLIES then
			s = s .. " (" .. checks[i].last .. ")"
		end
	end
	return s
end

setTickRate(20)

function onTick()
	ticks = ticks + 1

	if verdict == nil then
		local check = checks[current]

		if waitingTicks ~= nil then
			if reply ~= nil then
				local err, counts = check.check(reply)
				if err ~= nil then
					check.last = err
				elseif counts then
					check.good = check.good + 1
				else
					check.last = "not counted yet"
				end
				waitingTicks = nil
				current = current % #checks + 1
			else
				waitingTicks = waitingTicks + 1
				if waitingTicks > REPLY_TIMEOUT_TICKS then
					check.last = "no reply"
					waitingTicks = nil
					current = current % #checks + 1
				end
			end
		end

		local done = true
		for i = 1, #checks do
			done = done and checks[i].good >= GOOD_REPLIES
		end

		if done then
			verdict = "OBD2 PASS" .. summary()
		elseif ticks > TIMEOUT_TICKS then
			verdict = "OBD2 FAIL timed out" .. summary()
		elseif waitingTicks == nil then
			send(checks[current])
		end
	end

	if verdict ~= nil and ticks % 20 == 0 then
		print(verdict)
	end
end
