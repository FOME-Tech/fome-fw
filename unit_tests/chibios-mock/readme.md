# `mock-threads.h`

This framework allows us to test threading and hardware callbacks with full control of scheduling.

We have simulator running a real x86 implementation of ChibiOS but that one runs with real scheduler not
giving us the desired control precision.

# `hal.h`

Lets code that only needs ChibiOS's block device interface (`BaseBlockDevice`) build in the unit tests. The interface
itself comes from the real ChibiOS headers.
