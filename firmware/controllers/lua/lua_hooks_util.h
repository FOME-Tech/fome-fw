/*
 * lua_hooks_util.h
 *
 *  Created on: Nov 2, 2021
 *      Author: rusefi
 */

#pragma once

#include "rusefi_lua.h"

void configureRusefiLuaUtilHooks(lua_State* l);

// Like luaL_checknumber, but NaN and infinity (such as from a divide by zero in the script) are an error too.
// Use this for any number that's stored or acted on, so that one bad value can't get in to engine control.
float luaL_checkFiniteNumber(lua_State* l, int arg);
