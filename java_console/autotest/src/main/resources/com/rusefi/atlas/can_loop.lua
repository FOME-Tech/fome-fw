-- HW CI CAN loop: CAN1 and CAN2 are bridged on the rig. Each bus sends a numbered frame per tick, and the other bus
-- has to receive every one of them, in order, with the payload intact. The verdict is printed once a second so the
-- test sees it whenever it connects.
--
-- Bus numbers: txCan and canRxAdd take 1 and 2, but onCanRx is passed 0 and 1.
-- FOME's Lua has no base library: no pairs/ipairs/tostring, so plain numeric loops only.

local FRAMES = 50
local TIMEOUT_TICKS = 100 -- 5 s at 20 Hz

-- id: sent on bus 'from' (1-based), expected on bus index 'toIndex' (0-based)
local links = {
	{ id = 0x7A0, from = 1, toIndex = 1, name = "CAN1->CAN2", received = 0 },
	{ id = 0x7A1, from = 2, toIndex = 0, name = "CAN2->CAN1", received = 0 },
}

local sent = 0
local ticks = 0
local verdict = nil

for i = 1, #links do
	canRxAdd(links[i].id)
end

local function findLink(id)
	for i = 1, #links do
		if links[i].id == id then
			return links[i]
		end
	end
	return nil
end

local function fail(why)
	if verdict == nil then
		verdict = "CAN LOOP FAIL " .. why
	end
end

local function payload(seq, id)
	return { seq, id % 256, 0x55, 0xAA, 0x00, 0xFF, 0x12, 0x34 }
end

function onCanRx(bus, id, dlc, data)
	local link = findLink(id)
	if link == nil or verdict ~= nil then
		return
	end

	if bus ~= link.toIndex then
		fail(link.name .. " arrived on bus index " .. bus)
		return
	end

	local expected = payload(link.received % 256, id)
	if dlc ~= #expected then
		fail(link.name .. " frame " .. link.received .. " has dlc " .. dlc)
		return
	end
	for i = 1, dlc do
		if data[i] ~= expected[i] then
			fail(link.name .. " frame " .. link.received .. " byte " .. i .. " is " .. data[i]
				.. ", expected " .. expected[i])
			return
		end
	end

	link.received = link.received + 1
end

setTickRate(20)

function onTick()
	ticks = ticks + 1

	if verdict == nil then
		if sent < FRAMES then
			for i = 1, #links do
				txCan(links[i].from, links[i].id, 0, payload(sent % 256, links[i].id))
			end
			sent = sent + 1
		end

		local done = true
		local counts = ""
		for i = 1, #links do
			done = done and links[i].received == FRAMES
			counts = counts .. " " .. links[i].name .. " " .. links[i].received .. "/" .. FRAMES
		end

		if done then
			verdict = "CAN LOOP PASS" .. counts
		elseif ticks > TIMEOUT_TICKS then
			fail("timed out:" .. counts)
		end
	end

	if verdict ~= nil and ticks % 20 == 0 then
		print(verdict)
	end
end
