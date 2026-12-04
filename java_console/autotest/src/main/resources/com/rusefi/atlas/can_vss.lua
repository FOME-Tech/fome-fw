-- HW CI CAN VSS: fakes a BMW E8x/E9x MK60e5 ABS module on CAN2, which the ECU decodes on CAN1 (can_vss.cpp).
-- The speeds are CanVssTest's, keep them in step.

local VSS_KPH = 57
-- LF, RF, LR, RR: front average 41, rear 45, all four 43
local WHEELS_KPH = { 40, 42, 44, 46 }

-- 0x1A0 vehicle speed: bits 0-11 at 0.1 kph; drive direction (bits 12-14) 0, since 7 means invalid
local vss = VSS_KPH * 10
local vssFrame = { vss % 256, (vss // 256) % 16, 0, 0, 0, 0, 0, 0 }

-- 0x0CE wheel speeds: four signed 16 bit little endian, 0.0625 kph per bit
local wssFrame = {}
for i = 1, 4 do
	local raw = WHEELS_KPH[i] * 16
	wssFrame[2 * i - 1] = raw % 256
	wssFrame[2 * i] = raw // 256
end

setTickRate(20)

function onTick()
	txCan(2, 0x1A0, 0, vssFrame)
	txCan(2, 0x0CE, 0, wssFrame)
end
