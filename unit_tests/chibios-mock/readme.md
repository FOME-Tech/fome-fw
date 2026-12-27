# `mock-threads.h`

This framework allows us to test threading and hardware callbacks with full control of scheduling.

We have simulator running a real x86 implementation of ChibiOS but that one runs with real scheduler not
giving us the desired control precision.

# `hal.h`

Lets code that only needs ChibiOS's block device interface (`BaseBlockDevice`) build in the unit tests. The interface
itself comes from the real ChibiOS headers.

# `mock_can.h`

A fake CAN driver behind the ChibiOS API, included by `hal.h`. The firmware's CAN code, from `can_hw.cpp` up, runs on it
unchanged. Assign a bus's pins (see `mpu_util.h`) for it to start. Threads don't run in unit tests, so nothing is received
or sent periodically by itself: call `processCanRxMessage()` with a frame, and look at `CAND1.sent`.
