#!/usr/bin/env python3
"""
Strip a TunerStudio ini down to what TunerStudio reads: comments, indentation, blank lines and the spacing between
tokens all go. Nothing else changes: it checks that every remaining line has the same tokens as before, and fails if
not.

This is for the copy of the ini on the ECU's USB drive, which is compressed in to flash (see
hw_layer/mass_storage/create_ini_image.sh). The ini in tunerstudio/generated keeps its comments and layout, for
people to read.

usage: strip_ini.py input.ini output.ini
"""

import re
import sys

# A quoted string (which may contain \"), a separator, or a run of anything else that isn't space
TOKEN = re.compile(r'"(?:\\.|[^"\\])*"?|[,=]|[^\s,="]+')


def split_comment(line):
    """Splits a line at the first ; that isn't in a quoted string: returns the code and the comment."""
    in_quotes = False
    i = 0
    while i < len(line):
        ch = line[i]
        if in_quotes and ch == "\\":
            # Skip the escaped character, which may be a quote
            i += 2
            continue
        if ch == '"':
            in_quotes = not in_quotes
        elif ch == ";" and not in_quotes:
            return line[:i], line[i:]
        i += 1
    return line, ""


def tokens(line):
    """The tokens TunerStudio sees on a line: comments and spacing don't count."""
    return TOKEN.findall(split_comment(line)[0])


def compact(code):
    """Shrinks the spacing outside quoted strings: one space where there were several, none next to , or =."""
    out = []
    previous = None
    for match in TOKEN.finditer(code):
        token = match.group()
        had_space = previous is not None and previous.end() < match.start()
        if had_space and token not in ",=" and previous.group() not in ",=":
            out.append(" ")
        out.append(token)
        previous = match
    return "".join(out)


def strip_line(line):
    """The stripped line, or None if nothing is left of it."""
    line = line.strip()

    # Preprocessor lines (#define, #if...) are kept as they are, apart from indentation
    if line.startswith("#"):
        return line

    code = split_comment(line)[0].strip()
    if not code:
        return None

    return compact(code)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)

    # latin-1 maps every byte to a character and back, so whatever the encoding, nothing changes but what we strip
    with open(sys.argv[1], "rb") as f:
        original = f.read().decode("latin-1").splitlines()

    stripped = [s for s in (strip_line(line) for line in original) if s is not None]

    # Only comments and spacing may have gone: the lines with tokens, and their tokens, must be exactly the same
    before = [t for t in (tokens(line) for line in original) if t]
    after = [t for t in (tokens(line) for line in stripped) if t]
    if before != after:
        for number, (b, a) in enumerate(zip(before, after)):
            if b != a:
                sys.exit(f"strip_ini.py: line {number + 1} with tokens would change:\n  {b}\n  {a}")
        sys.exit(f"strip_ini.py: number of lines with tokens would change: {len(before)} to {len(after)}")

    with open(sys.argv[2], "wb") as f:
        f.write(("\n".join(stripped) + "\n").encode("latin-1"))


if __name__ == "__main__":
    main()
