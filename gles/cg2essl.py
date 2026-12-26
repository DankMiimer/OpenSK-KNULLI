#!/usr/bin/env python3
"""OpenSK-Vita's Cg programs as GLSL ES 3.10, for the SceGxm layer in this folder (gxm_gles.c).

  cg2essl.py --upstream DIR --c OUT.c [--dump DIR] [--only NAME]

The sources are read from an OpenSK-Vita checkout, nothing of them is kept here. OUT.c holds
  - gxc_program_table[]: what every program reads, in the format of upstream's engine/gfx/gxmcheck/program_table.py, which
    works most of it out. Uniforms of the default buffer are laid out as GLSL ES wants them (std140), 16 bytes each.
  - kes_programs[]: name, GLSL ES text, and the varyings with their sizes.

How a program is carried over:
  - half is mediump, float is highp.
  - BUFFER[0], BUFFER[1] and the default buffer are uniform blocks at bindings 0, 1, 2 (vertex) and 4, 5, 3 (fragment): SceGxm
    can give the two stages different memory. Two blocks of a program must not have a member of the same name, so those of a
    fragment program get an f_.
  - main keeps its body and becomes a function; a new main hands it the inputs. GXM's clip space has z in 0..w and its
    pictures start at the top, so the new main turns y over and stretches z.
  - A varying is as wide as the vertex program writes it. gxm_gles.c puts T_<semantic> (type) and G_<semantic>(v) (what the
    fragment program asked for) before the text of a fragment program."""
import argparse
import concurrent.futures
import glob
import os
import re
import sys

import cpp

HERE = os.path.dirname(os.path.abspath(__file__))
RENAME = {"lerp": "mix", "frac": "fract", "rsqrt": "inversesqrt", "tex2D": "texture", "texCUBE": "texture", "ddx": "dFdx",
          "ddy": "dFdy", "samplerCUBE": "samplerCube", "fmod": "cg_fmod", "atan2": "atan"}
RESERVED = {"flat", "sample", "smooth", "patch", "input", "output", "filter", "common", "active", "buffer", "shared", "noise",
            "varying", "attribute", "texture", "mix", "fract", "partition", "resource", "centroid", "coherent", "image", "using"}
TYPE = re.compile(r"(float|half|fixed|int|bool)([234])?(?:x([234]))?$")
IDENT = re.compile(r"[A-Za-z_]\w*$")
NUMBER = re.compile(r"(?:\d|\.\d)")
COMPARE = {"==": "equal", "!=": "notEqual", "<": "lessThan", ">": "greaterThan", "<=": "lessThanEqual", ">=": "greaterThanEqual"}

PRELUDE = """
#define saturate(x) clamp(x, 0.0, 1.0)
vec4 tex2Dlod(sampler2D s, vec4 t) { return textureLod(s, t.xy, t.w); }
vec4 mul(mat4 m, vec4 v) { return v * m; }
mediump float h_1(mediump float v) { return v; }
mediump vec2 h_2(mediump vec2 v) { return v; }
mediump vec2 h_2(mediump float v) { return vec2(v); }
mediump vec2 h_2(mediump vec3 v) { return v.xy; }
mediump vec2 h_2(mediump vec4 v) { return v.xy; }
mediump vec3 h_3(mediump vec3 v) { return v; }
mediump vec3 h_3(mediump float v) { return vec3(v); }
mediump vec3 h_3(mediump vec4 v) { return v.xyz; }
mediump vec4 h_4(mediump vec4 v) { return v; }
mediump vec4 h_4(mediump float v) { return vec4(v); }
vec3 cg_xxx(float v) { return vec3(v); }
"""


def glsl_type(t):
    m = TYPE.match(t)
    if not m:
        return RENAME.get(t, t)
    base, n, cols = m[1], m[2], m[3]
    if cols:
        return "mat" + n if n == cols else "mat%sx%s" % (cols, n)
    if base in ("int", "bool"):
        return base if not n else ("ivec" if base == "int" else "bvec") + n
    return "vec" + n if n else "float"


def comps(t):
    m = TYPE.match(t)
    return int(m[2] or 1)


def is_half(t):
    return t.startswith(("half", "fixed"))


def decl_type(t, stage):
    if t.startswith("sampler"):
        return RENAME.get(t, t)
    g = glsl_type(t)
    return "mediump " + g if is_half(t) else g


class Translator:
    def __init__(self, pt, stage):
        self.pt, self.stage = pt, stage
        self.width = {}  # of the variables seen so far

    def operand(self, ts, i):
        """end of the unary expression that starts at i"""
        while ts[i] in ("-", "+", "!"):
            i += 1
        if ts[i] == "(":
            i = self.pt.match(ts, i, ")") + 1
            # a cast in front of another operand
            if i < len(ts) and TYPE.match(ts[i - 2]) and ts[i - 3] == "(" and (ts[i] == "(" or IDENT.match(ts[i]) or NUMBER.match(ts[i])):
                return self.operand(ts, i)
        else:
            i += 1
        while i < len(ts):
            if ts[i] == ".":
                i += 2
            elif ts[i] == "[":
                i = self.pt.match(ts, i, "]") + 1
            elif ts[i] == "(":
                i = self.pt.match(ts, i, ")") + 1
            else:
                break
        return i

    def fits(self, t, value):
        """does the start value of a declaration have the declared width? Cg cuts a longer vector, and spreads a number"""
        n = comps(t)
        if len(value) == 1 and NUMBER.match(value[0]):
            return n == 1
        k = self.width.get(value[0], 0)
        return k <= n or (len(value) > 1 and value[1] in (".", "["))

    def expr(self, ts):
        out, i = [], 0
        while i < len(ts):
            t = ts[i]
            if TYPE.match(t) and i + 3 < len(ts) and IDENT.match(ts[i + 1]):
                self.width[ts[i + 1]] = comps(t)
                if ts[i + 2] == "=":
                    end, depth = i + 3, 0
                    while not (depth == 0 and ts[end] in (";", ",")):
                        depth += (ts[end] in "([{") - (ts[end] in ")]}")
                        end += 1
                    if not self.fits(t, ts[i + 3:end]):
                        ts = ts[:i + 3] + [t, "("] + ts[i + 3:end] + [")"] + ts[end:]
            if t == "(" and not (i and (IDENT.match(ts[i - 1]) and ts[i - 1] != "return")):
                end = self.pt.match(ts, i, ")")
                if ts[end + 1:end + 3] == [".", "xxx"]:
                    out += ["cg_xxx", "("] + self.expr(ts[i + 1:end]) + [")"]
                    i = end + 3
                    continue
            prev = ts[i - 1] if i else ""
            nxt = ts[i + 1] if i + 1 < len(ts) else ""
            if t == "(" and nxt and TYPE.match(nxt) and i + 2 < len(ts) and ts[i + 2] == ")":
                end = self.operand(ts, i + 3)
                inner = ts[i + 3:end]
                out += self.cast(nxt, inner)
                i = end
                continue
            if TYPE.match(t):
                if nxt == "(":
                    out.append(glsl_type(t))
                else:
                    out.append(decl_type(t, self.stage))
            elif t == "const" and prev in ("", ";", "{", "}", ")"):
                pass  # GLSL ES wants a constant expression behind it
            elif NUMBER.match(t):
                out.append(self.number(t))
            elif prev == "." or not IDENT.match(t):
                out.append(t)
            elif t in RENAME:
                out.append(RENAME[t])
            elif t in RESERVED:
                out.append(t + "_")
            else:
                out.append(t)
            i += 1
        return out

    @staticmethod
    def number(t):
        t = re.sub(r"[fhx]$", "", t)
        return t

    def cast(self, t, inner):
        n = comps(t)
        if inner[0] == "(" and self.pt.match(inner, 0, ")") == len(inner) - 1 and n > 1:
            depth = 0
            for k in range(1, len(inner) - 1):
                depth += (inner[k] in "([{") - (inner[k] in ")]}")
                if depth == 0 and inner[k] in COMPARE:
                    return [glsl_type(t), "(", COMPARE[inner[k]], "("] + self.expr(inner[1:k]) + [","] + self.expr(inner[k + 1:-1]) + [")", ")"]
        name = "h_%d" % n if is_half(t) and self.stage == "f" else glsl_type(t)
        return [name, "("] + self.expr(inner) + [")"]


def join(ts):
    out = ""
    for t in ts:
        if t in (";", "{", "}"):
            out += t + "\n"
        else:
            if out and out[-1] not in "\n(.[" and t not in (")", "]", ".", "[", ",", "("):
                out += " "
            out += t
    # no line breaks inside for (;;)
    return re.sub(r"for\(([^{\n]*;)\n ?([^{\n]*;)\n ?", r"for (\1 \2 ", out)


def functions_in_order(pt, text):
    """(return type, name, parameter tokens, semantic, body tokens) of every function, and the other top-level declarations"""
    ts = pt.TOKEN.findall(text)
    out, i = [], 0
    while i < len(ts):
        if ts[i] == ";":
            i += 1
            continue
        j = i
        while ts[j] not in ";({=":
            j += 1
        if ts[j] == "(" and ts[j - 1] != "BUFFER":
            end = pt.match(ts, j, ")")
            k = end + 1
            sem = []
            while ts[k] not in "{;":
                sem.append(ts[k])
                k += 1
            if ts[k] == ";":
                i = k + 1
                continue
            stop = pt.match(ts, k, "}")
            out.append(("f", [t for t in ts[i:j - 1] if t not in ("inline", "static")], ts[j - 1], ts[j + 1:end], "".join(sem[1:]), ts[k + 1:stop]))
            i = stop + 1
            continue
        j = i
        while ts[j] != ";":
            j = pt.match(ts, j, "}") + 1 if ts[j] == "{" else j + 1
        if "uniform" not in ts[i:j]:
            out.append(("d", ts[i:j]))
        i = j + 1
    return out


def sem_name(s):
    return {"COLOR": "COLOR0", "TEXCOORD": "TEXCOORD0"}.get(s, s)


def convert(pt, path, defines, name):
    text = source(path, defines)
    prog = from_text(pt, path, defines, name)
    stage = prog.stage
    tr = Translator(pt, stage)
    globals_, functions = pt.parse_file(text)
    main = functions["main"]
    live = {a[0] for a in prog.attrs} | {u[0] for u in prog.uniforms} | {s[0] for s in prog.samplers}
    blocks, dead = {}, []

    used, todo = set(), ["main"]
    while todo:
        f = todo.pop()
        if f not in used:
            used.add(f)
            todo += [t for t in functions[f].body if t in functions]

    # the default buffer: every uniform in whole float4, in the table's order
    uniforms, words = [], 0
    for (uname, buf, off, t, c, array, mask) in prog.uniforms:
        q = next(p for p in globals_ + main.params if p.name == uname)
        if buf == pt.DEFAULT_BUFFER:
            m = TYPE.match(q.type)
            rows = array
            uniforms.append((uname, buf, words, "f32", c, array, mask))
            size = 16 * rows if q.dims or m[3] or c > 2 else 16
            decl = "layout(row_major) highp %s %s" % (glsl_type(q.type), uname) if m[3] else \
                "%s%s %s%s" % ("highp ", glsl_type(q.type), uname, "[%d]" % array if q.dims else "")
            if q.dims and c != 4:
                raise SystemExit(name + ": array of " + q.type)
            blocks.setdefault(buf, []).append(decl)
            if not m[3] and c < 4: # up to the next 16 bytes
                blocks[buf].append("highp %s pad_%s%d" % ({1: "float", 2: "vec2", 3: "vec3"}[4 - c] if c != 1 else "float", stage, words))
                if c == 1:
                    blocks[buf] += ["highp float pad_%s%d" % (stage, words + 1), "highp float pad_%s%d" % (stage, words + 2)]
            words += size // 4
        else:
            uniforms.append((uname, buf, off, t, c, array, mask))
            blocks.setdefault(buf, []).append("highp vec4 %s[%d]" % (uname, array))
    prog.uniforms, prog.default = uniforms, words

    out = []
    if stage == "v":
        out.append("precision highp float;\nprecision highp int;\nprecision highp sampler2D;")
    else:
        hi = "highp" if name.startswith("shadow") else "mediump"
        out.append("precision highp float;\nprecision highp int;\nprecision %s sampler2D;\nprecision mediump samplerCube;" % hi)
    out.append(PRELUDE)
    for buf, members in sorted(blocks.items()):
        binding = {0: 0, 1: 1, pt.DEFAULT_BUFFER: 2}[buf] if stage == "v" else {0: 4, 1: 5, pt.DEFAULT_BUFFER: 3}[buf]
        if stage == "f":
            out += ["#define %s f_%s" % (u[0], u[0]) for u in uniforms if u[1] == buf]
        out.append("layout(std140, binding = %d) uniform B%d { %s; };" % (binding, binding, "; ".join(members)))

    def dead_decl(q):
        g = glsl_type(q.type)
        if q.dims:
            return "const %s %s[%d] = %s[%d](%s);" % (g, q.name, q.dims[0], g, q.dims[0], ", ".join([g + "(0.0)"] * q.dims[0]))
        return "const %s %s = %s(0.0);" % (g, q.name, g)

    varyings, call = [], []
    params = []
    body_pre, body_post = [], []
    for q in globals_:
        if q.name not in live and not q.type.startswith("sampler"):
            out.append(dead_decl(q))
    for q in list(globals_) + main.params:
        if q.type.startswith("sampler") and ("uniform" in q.quals or q in globals_):
            if stage == "v":  # both programs may name one sampler, and have it in different places: Mesa does not link that
                out.append("#define %s v_%s" % (q.name, q.name))
            if q.name in live:
                unit = next(s[1] for s in prog.samplers if s[0] == q.name)
                out.append("layout(binding = %d) uniform %s %s;" % (unit + (8 if stage == "v" else 0), RENAME.get(q.type, q.type), q.name))
            else:
                out.append("uniform %s %s;" % (RENAME.get(q.type, q.type), q.name))
    for q in main.params:
        if q.type.startswith("sampler"):
            continue
        if "uniform" in q.quals:
            if q.name not in live:
                out.append(dead_decl(q))
            continue
        g, sem, n = glsl_type(q.type), sem_name(q.semantic), comps(q.type)
        pname = q.name + "_" if q.name in RESERVED else q.name
        params.append("%s%s %s" % ("out " if "out" in q.quals else "", decl_type(q.type, stage), pname))
        local = "p_" + q.name
        if stage == "v":
            if "out" in q.quals:
                body_pre.append("%s %s;" % (decl_type(q.type, stage), local))
                if sem == "POSITION":
                    body_post.append("gl_Position = vec4(%s.x, -%s.y, 2.0 * %s.z - %s.w, %s.w);" % ((local,) * 5))
                else:
                    varyings.append((sem, n))
                    out.append("out %s%s v_%s;" % ("mediump " if is_half(q.type) else "highp ", g, sem))
                    body_post.append("v_%s = %s;" % (sem, local))
                call.append(local)
            elif q.name in live:
                reg = next(a[1] for a in prog.attrs if a[0] == q.name)
                out.append("layout(location = %d) in highp %s a_%s;" % (reg // 4, g, q.name))
                call.append("a_" + q.name)
            else:
                call.append(g + "(0.0)")
        else:
            if sem == "DEPTH":
                call.append("gl_FragDepth")
            elif sem == "WPOS":
                call.append("vec4(gl_FragCoord.xy * KES_WPOS, gl_FragCoord.zw)")
            elif sem == "FACE":
                call.append("(gl_FrontFacing ? 1.0 : -1.0)")
            else:
                varyings.append((sem, n))
                out.append("in %s T_%s v_%s;" % ("mediump" if is_half(q.type) else "highp", sem, sem))
                call.append("G_%s(v_%s)" % (sem, sem))

    for item in functions_in_order(pt, text):
        if item[0] == "d":
            out.append(join(["const" if x == "const" else y for x, y in zip(item[1], tr.expr(item[1]))]) + ";")
            continue
        _, ret, fname, ptoks, _, body = item
        if fname not in used:
            continue
        rtype = decl_type(ret[-1], stage) if ret[-1] != "void" else "void"
        tr.width = {}
        for p in functions[fname].params:
            if TYPE.match(p.type):
                tr.width[p.name] = comps(p.type)
        if fname == "main":
            plist = ", ".join(params)
            fname = "cg_main"
        else:
            ps = []
            for p in pt.split_commas(ptoks):
                if p == ["void"]:
                    continue
                q = pt.parse_param(p)
                dims = "".join("[%d]" % d for d in q.dims)
                qual = "inout " if "inout" in q.quals else "out " if "out" in q.quals else ""
                pname = q.name + "_" if q.name in RESERVED else q.name
                ps.append("%s%s %s%s" % (qual, decl_type(q.type, stage), pname, dims))
            plist = ", ".join(ps)
        out.append("%s %s(%s)\n{\n%s}" % (rtype, fname, plist, join(tr.expr(body))))
        if fname == "cg_main":
            main_ret = rtype
    if stage == "v":
        out.append("void main()\n{\n%s\ncg_main(%s);\n%s\n}" % ("\n".join(body_pre), ", ".join(call), "\n".join(body_post)))
    else:
        n = {"float": 1, "vec2": 2, "vec3": 3, "vec4": 4}[main_ret.split()[-1]]
        out.insert(1, "layout(location = 0) out mediump vec4 kes_colour;")
        pad = {1: "vec4(%s, 0.0, 0.0, 1.0)", 2: "vec4(%s, 0.0, 1.0)", 3: "vec4(%s, 1.0)", 4: "%s"}[n]
        out.append("void main()\n{\nkes_colour = %s;\n}" % (pad % ("cg_main(%s)" % ", ".join(call))))
    if stage == "f":
        out = plain_constants(out, name)
    at = out.index(PRELUDE)
    rest = "\n".join(out[at + 1:])
    out[at] = "\n".join(l for l in PRELUDE.splitlines() if l and re.search(r"\b%s\b" % re.search(r"(\w+)\(", l)[1], rest))
    prog.essl = "\n".join(out) + "\n"
    prog.vary = varyings
    return prog


FINE = {"kF17", "kF34"}  # the sky's sun: a power of something very near 1


def plain_constants(out, name):
    """Uniform blocks in a fragment program cost libmali 5 us of processor and 1.5 us of graphics chip for every draw; a handful of
    plain uniforms of half precision cost nothing. No program reads more than eight float4, so each becomes a uniform of its own,
    named after its buffer (F: uFrame, M: uMat, D: the default buffer) and place, which gxm_gles.c goes by."""
    found, keep, short = {}, [], {}
    for l in out:
        m = re.match(r"layout\(std140, binding = (\d)\) uniform B\d \{ (.*); \};$", l)
        if not m:
            if not re.match(r"#define (\w+) f_\1$", l):
                keep.append(l)
            continue
        letter, word = {"4": "F", "5": "M", "3": "D"}[m[1]], 0
        for d in m[2].split("; "):
            q = re.fullmatch(r"highp (float|vec[234]) (\w+)(\[\d+\])?", d)
            if not q or (q[3] and letter == "D"):
                raise SystemExit("%s: what to do with %s?" % (name, d))
            if letter != "D":
                short[q[2]] = letter
                continue
            n = 1 if q[1] == "float" else int(q[1][3])
            if not q[2].startswith("pad_"):
                k = "kD%d" % (word // 4)
                found[k] = "highp"
                keep.append("#define %s %s%s" % (q[2], k, "" if n == 4 else "." + "xyzw"[word % 4:word % 4 + n]))
            word += n

    def one(m):
        k = "k%s%d" % (short[m[1]], sum(int(x) for x in m[2].split("+")))
        found[k] = "highp" if k in FINE else "mediump"
        return k
    if short:
        keep = [re.sub(r"\b(%s)\[([\d +]+)\]" % "|".join(short), one, l) for l in keep]
        if any(re.search(r"\b(%s)\b" % "|".join(short), l) for l in keep):
            raise SystemExit(name + ": a constant that is not read by number")
    at = keep.index(PRELUDE) + 1
    return keep[:at] + ["uniform %s vec4 %s;" % (p, k) for k, p in sorted(found.items())] + keep[at:]


class FakeRun:
    """program_table.py runs a C compiler for its preprocessor; ours answers instead"""

    def __init__(self, text):
        self.stdout = text


BONES = "KES_BONES=1"


def source(path, defines):
    """the program's text; with BONES its model matrix is that of the vertex's bones (skinned_effects)"""
    text = cpp.run(path, [os.path.dirname(path)], defines)
    if BONES in defines:
        text, n = re.subn(r"uniform\s+float4\s+uModel\s*\[\s*3\s*\]", "float4 aBones, float4 aWeights", text)
        head, main, body = text.rpartition("void main(")
        at = body.index("{") + 1
        if n != 1 or not main:
            raise SystemExit(path + ": no model matrix to replace")
        text = head + main + body[:at] + """
    float4 r0, r1, r2;
    osk_skin_rows(aBones, aWeights, r0, r1, r2);
    float4 uModel[3];
    uModel[0] = r0; uModel[1] = r1; uModel[2] = r2;
""" + body[at:]
    return text


def from_text(pt, path, defines, name):
    class Sub:
        @staticmethod
        def run(cmd, **kw):
            return FakeRun(source(cmd[-1], [d[2:] for d in cmd if d.startswith("-D")]))
    keep, pt.subprocess = pt.subprocess, Sub
    try:
        p = pt.from_cg(path, ["cpp"], ["-D" + d for d in defines])
    finally:
        pt.subprocess = keep
    p.name = name
    return p


def over_twins(cg, files):
    """as upstream's engine/shaders/CMakeLists.txt: programs that are ever blended get a twin that writes colour x alpha"""
    out = []
    for f in files:
        name = os.path.basename(f)[:-3]
        if not name.endswith("_f"):
            continue
        text = open(f, encoding="utf-8").read()
        if re.search(r"inc_(lit|litnm|effect|effect2|effect2_pal|membrane)_frag[.]cg|OSK_OUT", text) and not re.search(r"_(add|sum|mlp)_", name):
            out.append((f, ["OSK_OVER=1"], name[:-2] + "_over_f"))
    return out


def skinned_effects(files):
    """Effect shaders on what a body wears (the glow of Daedric armour) have no bones upstream and stand stiff while the body
    moves: effect*_skin*_v, which kes_skinned (kes_hooks.c) puts in the place of effect*_v on skinned meshes"""
    out = []
    for f in files:
        m = re.fullmatch(r"(effect\w*?)(_pl)?_v", os.path.basename(f)[:-3])
        if m:
            out.append((f, ["OSK_SKIN=1", BONES], m[1] + "_skin" + (m[2] or "") + "_v"))
    return out


def c_string(s):
    return "\n".join('"%s\\n"' % l.replace("\\", "\\\\").replace('"', '\\"') for l in s.splitlines() if l.strip())


def job(args):
    upstream, path, defines, name = args
    sys.path.insert(0, os.path.join(upstream, "engine", "gfx", "gxmcheck"))
    import program_table as pt
    return convert(pt, path, defines, name)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--upstream", required=True)
    ap.add_argument("--c")
    ap.add_argument("--dump")
    ap.add_argument("--only")
    ap.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    a = ap.parse_args()
    sys.path.insert(0, os.path.join(a.upstream, "engine", "gfx", "gxmcheck"))
    import program_table as pt
    cg = os.path.join(a.upstream, "engine", "shaders")
    files = sorted(glob.glob(os.path.join(cg, "*_v.cg")) + glob.glob(os.path.join(cg, "*_f.cg")))
    jobs = [(f, [], os.path.basename(f)[:-3]) for f in files]
    jobs += over_twins(cg, files) + skinned_effects(files)
    if a.only:
        jobs = [j for j in jobs if re.fullmatch(a.only, j[2])]
    if len(jobs) < 4 or a.jobs < 2:
        progs = [job((a.upstream,) + j) for j in jobs]
    else:
        with concurrent.futures.ProcessPoolExecutor(a.jobs) as pool:
            progs = list(pool.map(job, [(a.upstream,) + j for j in jobs], chunksize=8))
    progs.sort(key=lambda p: p.name)
    if a.dump:
        os.makedirs(a.dump, exist_ok=True)
        for p in progs:
            head = "#version 310 es\n"
            if p.stage == "f":
                head += "#define KES_WPOS vec2(1.0)\n"
                for sem, n in p.vary:
                    head += "#define T_%s %s\n#define G_%s(v) v\n" % (sem, "vec%d" % n if n > 1 else "float", sem)
            with open(os.path.join(a.dump, p.name + (".vert" if p.stage == "v" else ".frag")), "w", encoding="utf-8", newline="\n") as f:
                f.write(head + p.essl)
    if a.c:
        with open(a.c, "w", encoding="utf-8", newline="\n") as f:
            f.write("/* generated by cg2essl.py from OpenSK-Vita's Cg sources */\n#include \"kes_programs.h\"\n")
            f.write("const char *const gxc_program_table[] = {\n")
            for line in pt.write(progs, "cg2essl.py").splitlines():
                if line and line[0] != "#":
                    f.write('"%s",\n' % line)
            f.write("0};\nconst KesProgram kes_programs[] = {\n")
            for p in progs:
                f.write('{"%s", "%s",\n%s},\n' % (p.name, " ".join("%s:%d" % v for v in p.vary), c_string(p.essl)))
            f.write("{0, 0, 0}};\n")
    print("%d programs, %d KB of GLSL ES" % (len(progs), sum(len(p.essl) for p in progs) >> 10))


if __name__ == "__main__":
    main()
