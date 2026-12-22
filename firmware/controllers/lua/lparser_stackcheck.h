/**
 * @file lparser_stackcheck.h
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Set the lowest stack address Lua's parser may recurse down to. A script nested deeply enough to go
 * below it fails to load with a syntax error. The default of nullptr means no limit.
 */
void luaSetParserStackLimit(const void* limit);

#ifdef __cplusplus
}
#endif
