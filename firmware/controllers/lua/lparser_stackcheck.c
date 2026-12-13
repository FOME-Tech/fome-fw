/**
 * @file lparser_stackcheck.c
 *
 * Builds Lua's parser with a check that the C stack isn't about to overflow.
 *
 * The parser is recursive: every nested statement or expression in a script uses more C stack.
 * Lua limits that to LUAI_MAXCCALLS (200) levels, but a few dozen are enough to overflow the Lua
 * thread's stack. That resets the ECU, again on every boot if the script is burned. With this
 * check, the script fails to load with an error instead.
 *
 * Only the parser needs this: scripts calling functions don't use any C stack, and we don't load
 * the parts of the Lua library that would let them recurse through C (pcall, metatables, etc).
 *
 * This file is compiled instead of lparser.c, so that Lua itself doesn't have to be modified.
 */

#define lparser_c
#define LUA_CORE

// clang-format off
#include "lprefix.h"

#include "lua.h"
#include "llex.h"
#include "lstate.h"
// clang-format on

#include "lparser_stackcheck.h"

static const char* stackLimit = NULL;

void luaSetParserStackLimit(const void* limit) {
	stackLimit = (const char*)limit;
}

// Called by the parser as it enters each statement and each (sub)expression
static void enterLevelChecked(LexState* ls) {
	// The stack grows down
	if ((const char*)__builtin_frame_address(0) < stackLimit) {
		luaX_syntaxerror(ls, "script too deeply nested");
	}

	luaE_incCstack(ls->L);
}

// lparser.c only uses luaE_incCstack from its enterlevel(ls) macro, always with the lexer state in a
// variable named ls. Use that instead of the lua_State, so the error can say which line it's on.
#define luaE_incCstack(L) enterLevelChecked(ls)

#include "lparser.c"
