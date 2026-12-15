/**
 * @file lundump_stub.c
 *
 * Replaces Lua's lundump.c, which loads precompiled bytecode. We only load source code, but Lua's loader
 * decides between the two at run time, so the linker can't tell that it's never used. Leaving it out saves
 * flash, and it recurses with no limit (once for each nested function in the bytecode).
 */

#define lundump_c
#define LUA_CORE

// clang-format off
#include "lprefix.h"

#include "lua.h"
#include "ldo.h"
#include "lobject.h"
#include "lundump.h"
// clang-format on

LClosure* luaU_undump(lua_State* L, ZIO* Z, const char* name) {
	(void)Z;
	(void)name;

	luaO_pushfstring(L, "precompiled scripts aren't supported");
	luaD_throw(L, LUA_ERRSYNTAX);
}
