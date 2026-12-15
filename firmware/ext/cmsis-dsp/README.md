A subset of Arm's CMSIS-DSP, copied from
	https://github.com/ARM-software/CMSIS-DSP
at commit 9f64ba31591e527c505951943b4b95b0eb2f834b. Licensed under Apache 2.0, see LICENSE.

That repo is very big, so only what a 1024 point `arm_rfft_fast_f32` needs is copied. All files are unmodified,
except `Source/arm_common_tables_bitrev512.c`, which has only the bit reversal table out of upstream's 2.9 MB
`arm_common_tables.c`. The twiddle factor tables aren't copied: `knock_spectrum.cpp` calculates them, to save flash. (`arm_compiler_specific.h` comes from upstream's `PrivateInclude`.)

The `arm_rfft_fast_init_*` functions aren't included, since they refer to the tables for every size. Fill in an
`arm_rfft_fast_instance_f32` instead, see `knock_spectrum.cpp`.

Builds that don't target ARM need `__GNUC_PYTHON__` defined: that's what tells CMSIS-DSP to do without CMSIS-Core.
