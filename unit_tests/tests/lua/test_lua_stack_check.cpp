#include "pch.h"

#include "rusefi_lua.h"
#include "lparser_stackcheck.h"

#include <string>

static void* testAlloc(void*, void* ptr, size_t, size_t nsize) {
	if (!nsize) {
		free(ptr);
		return nullptr;
	}

	return realloc(ptr, nsize);
}

static std::string repeat(const char* str, int count) {
	std::string result;
	for (int i = 0; i < count; i++) {
		result += str;
	}
	return result;
}

class LuaStackCheck : public ::testing::Test {
protected:
	// Plenty for a normal script, but not for one that approaches Lua's own limit of 200 levels
	static constexpr size_t stackBudget = 16 * 1024;

	void SetUp() override {
		setBudget(stackBudget);
	}

	void TearDown() override {
		luaSetParserStackLimit(nullptr);
	}

	void setBudget(size_t bytes) {
		luaSetParserStackLimit(reinterpret_cast<const char*>(__builtin_frame_address(0)) - bytes);
	}

	// Returns the error from loading the script, or empty if it loaded
	std::string load(const std::string& script) {
		std::string error;

		if (LUA_OK != luaL_loadstring(ls, script.c_str())) {
			error = lua_tostring(ls, -1);
		}

		lua_settop(ls, 0);
		return error;
	}

	void expectTooDeep(const std::string& script) {
		// Without the limit there's nothing wrong with it
		luaSetParserStackLimit(nullptr);
		EXPECT_EQ("", load(script));

		setBudget(stackBudget);
		EXPECT_NE(std::string::npos, load(script).find("script too deeply nested"));

		// A failed script doesn't affect the next one
		EXPECT_EQ("", load("x = 1 + 2"));
	}

	LuaHandle ls{lua_newstate(testAlloc, nullptr)};
};

TEST_F(LuaStackCheck, NormalScript) {
	EXPECT_EQ("", load(R"(
		function onTick()
			for i = 1, 10 do
				if i > 5 then
					x = math.floor(math.max(i, (i + 1) * 2))
				end
			end
		end
	)"));
}

TEST_F(LuaStackCheck, NestedParentheses) {
	expectTooDeep("x = " + repeat("(", 180) + "1" + repeat(")", 180));
}

TEST_F(LuaStackCheck, Concatenation) {
	expectTooDeep("x = " + repeat("a .. ", 180) + "a");
}

TEST_F(LuaStackCheck, ElseIfNests) {
	expectTooDeep(repeat("if a == 1 then b = 1 else ", 180) + "b = 2 " + repeat("end ", 180));
}

TEST_F(LuaStackCheck, LongButNotNested) {
	// These are parsed in a loop, so they can be any length
	EXPECT_EQ("", load("if a == 1 then b = 1 " + repeat("elseif a == 2 then b = 2 ", 500) + "end"));
	EXPECT_EQ("", load("x = " + repeat("a + ", 500) + "a"));
	EXPECT_EQ("", load(repeat("x = 1\n", 500)));
}

TEST_F(LuaStackCheck, ErrorHasLineNumber) {
	auto error = load("a = 1\nb = 2\nx = " + repeat("(", 180) + "1" + repeat(")", 180));

	EXPECT_NE(std::string::npos, error.find(":3: script too deeply nested")) << error;
}
