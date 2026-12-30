#pragma once

#if HAL_USE_CAN
CANDriver* detectCanDevice(brain_pin_e pinRx, brain_pin_e pinTx);
inline void stopCanDevice(CANDriver* device) {
	canStop(device);
}
#endif // HAL_USE_CAN

inline bool allowFlashWhileRunning() {
	return true;
}
