#!/usr/bin/env python3
"""Shows that the English checkers are the Russian originals with only the text changed. Usage: python3 compare_english.py [original copy]

Comments are dropped. Everything else must be the same, piece by piece: names, numbers, operators, and strings too.
Only one difference is allowed: a string with Russian letters may have another wording. Code inside such a string,
${...} in JavaScript and %d and the like in C++, must still be the same. All reworded strings are printed.
"""
import re
import sys

RUSSIAN = re.compile("[\u0400-\u04ff]")
FORMAT = re.compile(r"%[-+ #0-9.*]*(?:hh|h|ll|l|z)?[a-zA-Z%]")
WORD = re.compile(r"\w+")


def tokens(text, js):
    """List of (kind, value). For a template string `...${code}...` the value is (text, [tokens of each code part])."""
    out, i, n = [], 0, len(text)

    def quoted(i, end):
        j = i + 1
        while text[j] != end:
            j += 2 if text[j] == "\\" else 1
        return j + 1

    def code_end(k):
        """Index of the } that closes the code part ${ which starts at k."""
        depth = 1
        while True:
            c = text[k]
            if c in "'\"":
                k = quoted(k, c)
                continue
            if c == "`":
                k = template_end(k + 1)
            depth += {"{": 1, "}": -1}.get(c, 0)
            if not depth:
                return k
            k += 1

    def template_end(k):
        """Index of the ` that closes the template string whose text starts at k."""
        while text[k] != "`":
            if text.startswith("${", k):
                k = code_end(k + 2)
            k += 2 if text[k] == "\\" else 1
        return k

    while i < n:
        c = text[i]
        if c.isspace():
            i += 1
        elif text.startswith("//", i):
            i = text.find("\n", i) if "\n" in text[i:] else n
        elif text.startswith("/*", i):
            i = text.index("*/", i) + 2
        elif js and c == "`":
            words, parts, j = "", [], i + 1
            while text[j] != "`":
                if text[j] == "\\":
                    words, j = words + text[j:j + 2], j + 2
                elif text.startswith("${", j):
                    k = code_end(j + 2)
                    parts.append(tokens(text[j + 2:k], js))
                    words, j = words + "${}", k + 1
                else:
                    words, j = words + text[j], j + 1
            out.append(("template", (words, parts)))
            i = j + 1
        elif c in "\"'" and not (c == "'" and not js and out and out[-1][0] == "word" and out[-1][1][0].isdigit() and text[i - 1].isalnum()):
            j = quoted(i, c)
            out.append(("string", text[i:j]))
            i = j
        elif js and c == "/" and (not out or out[-1][0] == "sign" and out[-1][1] not in ")]}" or out[-1] == ("word", "return")):
            j = quoted(i, "/")  # a regular expression
            out.append(("regexp", text[i:j]))
            i = j
        elif WORD.match(text, i):
            j = WORD.match(text, i).end()
            out.append(("word", text[i:j]))
            i = j
        else:
            out.append(("sign", c))
            i += 1
    return out


def compare(a, b, reworded):
    """Returns a description of the first difference that is not allowed, or None."""
    for x, y in zip(a, b):
        if x == y:
            continue
        if x[0] != y[0] or x[0] not in ("string", "template"):
            return f"{x} / {y}"
        if x[0] == "template":
            (old, inner), (new, inner2) = x[1], y[1]
            if len(inner) != len(inner2):
                return f"{old} / {new}"
            for p, q in zip(inner, inner2):
                wrong = compare(p, q, reworded)
                if wrong:
                    return wrong
        else:
            old, new = x[1], y[1]
        if old != new:
            if not RUSSIAN.search(old) or FORMAT.findall(old) != FORMAT.findall(new):
                return f"{old} / {new}"
            reworded.append((old, new))
    return None if len(a) == len(b) else f"different length: {len(a)} and {len(b)}"


def main():
    pairs = [sys.argv[1:3]] if len(sys.argv) == 3 else [("verify5.cpp", "verify5_english.cpp"), ("check2.mjs", "check2_english.mjs")]
    bad = 0
    for old, new in pairs:
        a, b = (tokens(open(name, encoding="utf-8").read(), name.endswith(".mjs")) for name in (old, new))
        reworded = []
        wrong = compare(a, b, reworded)
        for x, y in reworded:
            print(f"  {x}  ->  {y}")
        print(f"{old} and {new}: " + (f"DIFFERENT CODE: {wrong}" if wrong else f"SAME CODE, {len(a)} pieces compared, {len(reworded)} messages reworded"))
        bad += wrong is not None
    sys.exit(bad > 0)


if __name__ == "__main__":
    main()
