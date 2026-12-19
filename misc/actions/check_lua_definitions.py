#!/usr/bin/env python3
"""Checks that firmware/controllers/lua/fome.d.lua matches the Lua API that the firmware registers."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LUA_DIR = ROOT / "firmware/controllers/lua"
SENSOR_TYPES = ROOT / "firmware/controllers/sensors/sensor_type.h"
DEFINITIONS = LUA_DIR / "fome.d.lua"

# Defined by the user's script and called by the firmware
CALLBACKS = {"onTick", "onCanRx"}


def read_cpp(path):
    text = path.read_text(encoding="utf-8")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//.*", "", text)


def firmware_api():
    functions = set()
    for path in sorted(LUA_DIR.glob("*.cpp")):
        source = read_cpp(path)
        functions.update(re.findall(r'lua_register\(\s*\w+,\s*"(\w+)"', source))

        # LuaClass<Timer> luaTimer(l, "Timer"); luaTimer.ctor().fun("reset", ...).fun(...);
        for variable, name in re.findall(r'LuaClass<\w+>\s+(\w+)\(\w+,\s*"(\w+)"\)', source):
            chain = re.search(rf"\b{variable}\.ctor.*?;", source, flags=re.S)
            functions.add(f"{name}.new")
            functions.update(f"{name}:{method}" for method in re.findall(r'\.fun\("(\w+)"', chain[0]))
    return functions


def firmware_sensors():
    body = re.search(r"enum class SensorType[^{]*\{(.*?)\}", read_cpp(SENSOR_TYPES), flags=re.S)[1]
    return set(re.findall(r"\w+", body)) - {"Invalid", "PlaceholderLast"}


def main():
    definitions = DEFINITIONS.read_text(encoding="utf-8")
    errors = []

    def compare(what, firmware, defined):
        if not firmware:
            errors.append(f"Found no {what}s in the firmware: this script needs updating")
        errors.extend(f"{what} missing from the definitions: {name}" for name in sorted(firmware - defined))
        errors.extend(f"{what} not in the firmware: {name}" for name in sorted(defined - firmware))

    functions = re.findall(r"((?:^---.*\n)*)^function ([\w.:]+)\((.*?)\) end$", definitions, flags=re.M)
    compare("function", firmware_api(), {name for _, name, _ in functions} - CALLBACKS)

    sensors = re.search(r"---@alias FomeSensorName\n((?:---\|.*\n)+)", definitions)[1]
    compare("sensor", firmware_sensors(), set(re.findall(r'---\| "(\w+)"', sensors)))

    for comment, name, parameters in functions:
        if re.findall(r"---@param (\w+)", comment) != re.findall(r"\w+", parameters):
            errors.append(f"@param lines don't match the parameters of {name}")

    if errors:
        print(f"{DEFINITIONS.relative_to(ROOT)} doesn't match the firmware:")
        print("\n".join(f"  {error}" for error in errors))
        return 1

    print(f"{DEFINITIONS.relative_to(ROOT)} matches the firmware")
    return 0


if __name__ == "__main__":
    sys.exit(main())
