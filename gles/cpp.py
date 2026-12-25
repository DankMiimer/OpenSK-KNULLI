#!/usr/bin/env python3
"""A small C preprocessor, enough for OpenSK's Cg sources: #include "x", #define (also with parameters), #undef, #if and
friends. It takes the arguments program_table.py gives its --cc, so the shaders can be converted without a C compiler.

  cpp.py -E -P -x c -w -I DIR -DNAME=1 FILE"""
import os
import re
import sys

TOKEN = re.compile(r"[A-Za-z_]\w*|(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?\w*|\"[^\"]*\"|[-+*/%<>=!&|^]=|&&|\|\||\+\+|--|<<|>>|\s+|.")


def tokens(s):
    return TOKEN.findall(s)


class Cpp:
    def __init__(self, dirs, defines):
        self.dirs, self.macros, self.out = dirs, {}, []
        for d in defines:
            name, _, value = d.partition("=")
            self.macros[name] = (None, tokens(value or "1"))

    @staticmethod
    def args(ts, i):
        """arguments of the call whose '(' is at i -> (list of token lists, index after ')')"""
        out, cur, depth, i = [], [], 0, i + 1
        while True:
            t = ts[i]
            if t == ")" and depth == 0:
                out.append(cur)
                return out, i + 1
            if t == "," and depth == 0:
                out.append(cur)
                cur = []
            else:
                depth += (t in "([{") - (t in ")]}")
                cur.append(t)
            i += 1

    def expand(self, ts, hide=frozenset()):
        out, i = [], 0
        while i < len(ts):
            t = ts[i]
            m = self.macros.get(t) if t not in hide else None
            if m is None:
                out.append(t)
                i += 1
            elif m[0] is None:
                out += self.expand(m[1], hide | {t})
                i += 1
            else:
                j = i + 1
                while j < len(ts) and ts[j].isspace():
                    j += 1
                if j >= len(ts) or ts[j] != "(":
                    out.append(t)
                    i += 1
                    continue
                args, i = self.args(ts, j)
                sub = {p: self.expand(a, hide) for p, a in zip(m[0], args)}
                body = [x for b in m[1] for x in (sub[b] if b in sub else [b])]
                out += self.expand(body, hide | {t})
        return out

    def test(self, text):
        text = re.sub(r"defined\s*\(\s*(\w+)\s*\)|defined\s+(\w+)", lambda k: str(int((k[1] or k[2]) in self.macros)), text)
        s = "".join(self.expand(tokens(text)))
        s = re.sub(r"[A-Za-z_]\w*", "0", s)
        s = s.replace("&&", " and ").replace("||", " or ").replace("/", "//")
        s = re.sub(r"!(?!=)", " not ", s)
        return bool(eval(s, {"__builtins__": {}}))  # digits and operators only

    def file(self, path):
        text = open(path, encoding="utf-8").read().replace("\\\n", " ")
        text = re.sub(r"/\*.*?\*/", lambda k: " " + "\n" * k[0].count("\n"), text, flags=re.S)
        text = re.sub(r"//[^\n]*", "", text)
        on, block = [], []  # (this branch counts, one was taken, the outside counts)

        def flush():
            if block:
                self.out.append("".join(self.expand(tokens("\n".join(block)))))
                block.clear()

        for line in text.split("\n"):
            live = all(x[0] for x in on)
            m = re.match(r"\s*#\s*(\w+)\s*(.*)", line)
            if not m:
                if live and line.strip():
                    block.append(line)
                continue
            key, rest = m[1], m[2].strip()
            if key in ("if", "ifdef", "ifndef"):
                ok = live and (self.test(rest) if key == "if" else (rest in self.macros) == (key == "ifdef"))
                on.append((ok, ok, live))
            elif key == "elif":
                _, taken, outside = on.pop()
                ok = outside and not taken and self.test(rest)
                on.append((ok, taken or ok, outside))
            elif key == "else":
                _, taken, outside = on.pop()
                on.append((outside and not taken, True, outside))
            elif key == "endif":
                on.pop()
            elif not live:
                continue
            elif key == "define":
                flush()
                d = re.match(r"(\w+)(\(([^)]*)\))?\s*(.*)", rest)
                self.macros[d[1]] = ([p.strip() for p in d[3].split(",")] if d[2] else None, tokens(d[4]))
            elif key == "undef":
                flush()
                self.macros.pop(rest, None)
            elif key == "include":
                flush()
                name = rest.strip('"<>')
                for d in [os.path.dirname(path)] + self.dirs:
                    if os.path.exists(os.path.join(d, name)):
                        self.file(os.path.join(d, name))
                        break
                else:
                    raise SystemExit("%s: no %s" % (path, name))
            elif key == "error":
                raise SystemExit("%s: #error %s" % (path, rest))
        flush()


def run(path, dirs=(), defines=()):
    p = Cpp(list(dirs), defines)
    p.file(path)
    return "\n".join(p.out)


def main(argv):
    dirs, defines, path, i = [], [], None, 0
    while i < len(argv):
        a = argv[i]
        if a == "-I":
            i += 1
            dirs.append(argv[i])
        elif a.startswith("-D"):
            defines.append(a[2:])
        elif a == "-x":
            i += 1
        elif not a.startswith("-"):
            path = a
        i += 1
    sys.stdout.write(run(path, dirs, defines) + "\n")


if __name__ == "__main__":
    main(sys.argv[1:])
