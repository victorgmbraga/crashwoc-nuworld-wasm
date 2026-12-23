#!/usr/bin/env python3
"""Compiler launcher: double arithmetic and C runtime float calls go through src/hle/eedouble.c, what processors answer
differently through src/hle/fpconv.c."""
from __future__ import annotations

import re
import struct
import subprocess
import sys
import tomllib
from pathlib import Path

CONSTRAINED = re.compile(r"@llvm\.experimental\.constrained\.(\w+)\.([\w.]+)\(")
HELPERS = {
    ("fadd", "f64"): ("nw_sd_add", 2),
    ("fsub", "f64"): ("nw_sd_sub", 2),
    ("fmul", "f64"): ("nw_sd_mul", 2),
    ("fdiv", "f64"): ("nw_sd_div", 2),
    ("fma", "f64"): ("nw_sd_fma", 3),
    ("fptrunc", "f32.f64"): ("nw_sd_to_f32", 1),
    ("sitofp", "f32.i64"): ("nw_sd_s64_to_f32", 1),
    ("uitofp", "f32.i64"): ("nw_sd_u64_to_f32", 1),
    ("fadd", "f32"): ("nw_fpu_add", 2),
    ("fsub", "f32"): ("nw_fpu_sub", 2),
    ("fdiv", "f32"): ("nw_fpu_div", 2),
    ("sqrt", "f32"): ("nw_fpu_sqrt", 1),
}
HELPER_DECLS = {
    "nw_sd_add": "double @nw_sd_add(double, double)",
    "nw_sd_sub": "double @nw_sd_sub(double, double)",
    "nw_sd_mul": "double @nw_sd_mul(double, double)",
    "nw_sd_div": "double @nw_sd_div(double, double)",
    "nw_sd_fma": "double @nw_sd_fma(double, double, double)",
    "nw_sd_to_f32": "float @nw_sd_to_f32(double)",
    "nw_sd_s64_to_f32": "float @nw_sd_s64_to_f32(i64)",
    "nw_sd_u64_to_f32": "float @nw_sd_u64_to_f32(i64)",
    "nw_fpu_add": "float @nw_fpu_add(float, float)",
    "nw_fpu_sub": "float @nw_fpu_sub(float, float)",
    "nw_fpu_div": "float @nw_fpu_div(float, float)",
    "nw_fpu_sqrt": "float @nw_fpu_sqrt(float)",
    "nw_fp_f64_flush": "double @nw_fp_f64_flush(double)",
}
for _f, _t in (("f32", "float"), ("f64", "double")):
    for _op in ("min", "max"):
        HELPERS[_op + "num", _f] = (f"nw_fp_{_f}_{_op}", 2)
        HELPER_DECLS[f"nw_fp_{_f}_{_op}"] = f"{_t} @nw_fp_{_f}_{_op}({_t}, {_t})"
    for _s, _n in ((s, n) for s in "su" for n in (8, 16, 32, 64)):
        _name = f"nw_fp_{_f}_{_s if _n > 16 else 'i'}{_n}"
        HELPERS[f"fpto{_s}i", f"i{_n}.{_f}"] = (_name, 1)
        HELPER_DECLS[_name] = f"i{_n} @{_name}({_t})"
# WebAssembly has no rounding mode: what MXCSR does to the remaining singles on x86, toward zero and without denormals.
WASM_HELPERS = {
    ("fmul", "f32"): ("nw_rz_mul", 2),
    ("sitofp", "f32.i32"): ("nw_rz_s32", 1),
    ("uitofp", "f32.i32"): ("nw_rz_u32", 1),
}
# The VU0's: no guard bits (nw_fpu_add's), the division toward zero.
WASM_VU0_HELPERS = {
    ("fadd", "f32"): ("nw_rz_add", 2),
    ("fsub", "f32"): ("nw_rz_sub", 2),
    ("fdiv", "f32"): ("nw_rz_div", 2),
    ("sqrt", "f32"): ("nw_rz_sqrt", 1),
}
HELPER_DECLS |= {
    "nw_rz_add": "float @nw_rz_add(float, float)",
    "nw_rz_sub": "float @nw_rz_sub(float, float)",
    "nw_rz_mul": "float @nw_rz_mul(float, float)",
    "nw_rz_div": "float @nw_rz_div(float, float)",
    "nw_rz_sqrt": "float @nw_rz_sqrt(float)",
    "nw_rz_s32": "float @nw_rz_s32(i32)",
    "nw_rz_u32": "float @nw_rz_u32(i32)",
}
WASM_TRIPLE = re.compile(r'^target triple = "wasm', re.M)
WASM_SINGLE = {"fadd", "fsub", "fmul", "fdiv", "sqrt", "fma", "fmuladd", "sitofp", "uitofp"}
WASM_PLAIN = re.compile(r"=\s*fmul\b[^=]*\bfloat\b|=\s*[su]itofp\s+i32\b.*\bto float\b")
EXACT_SMALL = re.compile(r"f32\.i(1|8|16)$")
# Exact in any rounding, and the same from every processor.
EXACT = {"fpext", "fcmp", "fcmps", "floor", "ceil", "trunc", "round"}
EXACT_INT = re.compile(r"f(32|64)\.i(8|16|32)$")
PLAIN = re.compile(r"=\s*(?:f(?:add|sub|mul|div|rem)\b[^=]*\bdouble\b|frem\b|fptrunc\s+(?:<[^>]*>\s*)?double\b|"
                   r"[su]itofp\s+(?:<[^>]*>\s*)?i64\b|fpto[su]i\b)|@llvm\.(?:m(?:in|ax)(?:num|imum)|fpto[su]i\.sat)\.")
# Lowered to C runtime calls after the rewrite.
LIBM = re.compile(r"@llvm\.(?:experimental\.constrained\.)?(?:sin|cos|tan|asin|acos|atan|atan2|sinh|cosh|tanh|exp|"
                  r"exp2|exp10|log|log2|log10|pow|powi|frem)\.")
DEFINE = re.compile(r"^define\b[^@]*@\"?([\w.$]+)\"?\(")
# Called as nw_host_<name>.
HOST_FP = ("sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh", "exp", "exp2", "expm1",
           "log", "log2", "log10", "log1p", "pow", "fmod", "remainder", "cbrt", "hypot")
HOST = {*HOST_FP, *(f + "f" for f in HOST_FP), "atof", "strtod", "strtof"}
HOST_REF = re.compile(r"@(" + "|".join(sorted(HOST, key=len, reverse=True)) + r")(?![\w.$])")
# Every one of those calls stands in this list with its reason; a unit that differs from it does not build.
HOST_LIST = Path(__file__).resolve().parent / "host_calls.toml"
HOST_SITE = re.compile(r"(?<![\w.])(?<!->)(" + "|".join(sorted(HOST, key=len, reverse=True)) + r")\s*\(")
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
# One system's headers send a call through another name: Windows' hypot through _hypot, glibc's atof through strtod.
TWIN = re.compile(r"(?<!\w)@_(hypotf?)(?![\w.$])")
THROUGH = {"atof": "strtod"}
# -fmath-errno keeps these calls on every system.
LIBC = re.compile(r"@(sqrtf|lroundf)(?![\w.$])")


FPU = {"fadd", "fsub", "fdiv", "sqrt"}
PLAIN_FLOAT = re.compile(r"=\s*f(?:add|sub|div)\b[^=]*\bfloat\b|@llvm\.sqrt\.v\d+f32\(")
SQRT = "@llvm.sqrt.f32("
VU0 = re.compile(r"vu0", re.I)
# src/hle/libm.c sets their mode, in which a denormal does not compare as 0.
LIBM_UNIT = re.compile(r"/newlib/libm/")
DOUBLE = {"fadd", "fsub", "fmul", "fdiv"}
COMPARE = re.compile(r"@llvm\.experimental\.constrained\.fcmps?\.f64\(")


class Unsupported(Exception):
    pass


def operands(text: str, start: int) -> tuple[list[str], int]:
    depth, args, cur = 0, [], start + 1
    for i in range(start, len(text)):
        c = text[i]
        if c in "([{<":
            depth += 1
        elif c in ")]}>":
            depth -= 1
            if depth == 0:
                args.append(text[cur:i].strip())
                return args, i + 1
        elif c == "," and depth == 1:
            args.append(text[cur:i].strip())
            cur = i + 1
    raise Unsupported("unterminated call")


def rewrite_line(line: str, fn: str, used: set[str], fpu: bool = True, double: bool = True, wasm: bool = False) -> str:
    out, pos = [], 0
    for m in CONSTRAINED.finditer(line):
        op, over = m.group(1), m.group(2)
        helper = HELPERS.get((op, over))
        if op in DOUBLE and over == "f64" and not double:
            continue
        if wasm:
            helper = WASM_HELPERS.get((op, over)) or (not fpu and WASM_VU0_HELPERS.get((op, over))) or helper
            if helper is None and op in WASM_SINGLE and "f32" in over and not EXACT_SMALL.search(over):
                raise Unsupported(f"{fn}: no EE float for {op}.{over}")
        elif op in FPU and over == "f32" and not fpu:
            continue
        if helper is None:
            if fpu and op in FPU and over.endswith("f32"):
                raise Unsupported(f"{fn}: no EE float for {op}.{over}")
            if op not in EXACT and not (op in ("sitofp", "uitofp") and EXACT_INT.search(over)) and not (
                    op in {"fmul", *FPU} and over.endswith("f32")):
                raise Unsupported(f"{fn}: no helper for {op}.{over}")
            continue
        name, n = helper
        args, end = operands(line, m.end() - 1)
        out.append(line[pos:m.start()])
        out.append(f"@{name}({', '.join(args[:n])})")
        pos = end
        used.add(name)
    out.append(line[pos:])
    return "".join(out)


LOOSE = Path(__file__).resolve().parent.parent / "src" / "web" / "loose.c"
LOOSE_ENTRY = re.compile(r"^NW_LOOSE(?:_NONE)?\((?:(\w+), )?(\w+),\s*\(([^)]*)\)", re.M)
LOOSE_VARIADIC = re.compile(r"^NW_LOOSE_VARIADIC\((\w+), (\w+)\)", re.M)
LOOSE_TYPES = {"void": "void", "int": "i32", "float": "float", "double": "double"}
DECLARE = re.compile(r"^declare (?:[\w()]+ )*?(void|i1|i8|i16|i32|i64|ptr|float|double) @([\w.$]+)\((.*?)\)")
CALL_SIGNATURE = r"\bcall (?:[\w()]+ )*?(void|i1|i8|i16|i32|ptr|float|double)(?: \([^()]*\))? @{}\("


def loose_calls() -> dict[str, tuple[str, list[str]]]:
    """Functions retail calls through a prototype WebAssembly refuses: the signature of those calls."""
    out = {}
    for ret, name, params in LOOSE_ENTRY.findall(LOOSE.read_text(encoding="utf-8")):
        types = [] if params == "void" else [LOOSE_TYPES[p.split()[0]] for p in params.split(",")]
        out[name] = LOOSE_TYPES[ret or "int"], types
    return out


def loose_results() -> dict[str, str]:
    """Variadic functions retail declares with no result, which their definition has."""
    return {name: LOOSE_TYPES[ret] for name, ret in LOOSE_VARIADIC.findall(LOOSE.read_text(encoding="utf-8"))}


def value_type(arg: str) -> str:
    kind = arg.split()[0]
    return "i32" if kind in ("ptr", "i1", "i8", "i16") else kind


def give_results(lines: list[str], results: dict[str, str]) -> None:
    """Rewrites in place the calls to variadic functions that ignore the result by declaring none."""
    for name, ret in results.items():
        call = re.compile(rf"^(\s*)((?:tail |notail |musttail )?call (?:[\w()]+ )*?)void( \([^()]*\.\.\.\) @{re.escape(name)}\()")
        for i, line in enumerate(lines):
            if line.startswith("declare ") and f"@{name}(" in line:
                lines[i] = line.replace(f"void @{name}(", f"{ret} @{name}(")
            else:
                lines[i] = call.sub(rf"\1%nw.loose{i} = \2{ret}\3", line)


def redirect_loose(lines: list[str], defined: set[str], loose: dict[str, tuple[str, list[str]]]) -> None:
    """Rewrites in place the calls made with a loose signature to src/web/loose.c's adapters."""
    names = {m.group(2) for line in lines if (m := DECLARE.match(line))} & loose.keys() - defined
    added = {}
    for name in names:
        if f"nw_loose_{name}" in defined:
            continue
        ret, params = loose[name]
        call = re.compile(CALL_SIGNATURE.format(re.escape(name)))
        for i, line in enumerate(lines):
            m = call.search(line)
            if m is None:
                continue
            args, _end = operands(line, m.end() - 1)
            types = [value_type(a) for a in args if a]
            if types == params and value_type(m.group(1)) == ret:
                lines[i] = (line[:m.start()] + re.sub(r" \([^()]*\) @", " @", m.group(0)).replace(f"@{name}(", f"@nw_loose_{name}(")
                            + line[m.end():])
                added[name] = f"declare {m.group(1)} @nw_loose_{name}({', '.join(a.split()[0] for a in args if a)})"
    lines += added.values()


CONSTRAINED_CALL = re.compile(r"^(\s*)(%[\w.]+) = (?:tail |notail )?call (?:\w+ )*?(\S+) "
                              r"@llvm\.experimental\.constrained\.(\w+)\.[\w.]+\(")
WASM_CASTS = {"fpext": "fpext", "sitofp": "sitofp", "uitofp": "uitofp", "fptrunc": "fptrunc"}
WASM_CALLS = {"floor", "ceil", "trunc", "round"}


SMALLEST = {"float": 2.0 ** -126, "double": 2.0 ** -1022}  # normal ones


def constant(text: str) -> float | None:
    """LLVM's spelling of a float or double; None for a value or anything else."""
    if re.fullmatch(r"0x[0-9A-F]{16}", text):
        return struct.unpack(">d", bytes.fromhex(text[2:]))[0]
    try:
        return float(text)
    except ValueError:
        return None


def wasm_flushed(args: list[str], name: str, indent: str, sign: bool = False) -> tuple[str, list[str]]:
    """Operands with denormals as 0, which MXCSR makes them on x86. Beside a constant far from 0 it changes nothing."""
    before, out = "", []
    if any((c := constant(a.split()[1])) is not None and not abs(c) < SMALLEST[a.split()[0]] for a in args):
        return "", args
    for k, arg in enumerate(args):
        kind, value = arg.split()
        if value.startswith("%"):
            new, bits = f"%nw.{name[1:]}.{k}", {"float": "f32", "double": "f64"}[kind]
            least = {"float": "0x3810000000000000", "double": "0x0010000000000000"}[kind]
            before += (f"{indent}{new}.abs = call {kind} @llvm.fabs.{bits}({kind} {value})\n"
                       f"{indent}{new}.small = fcmp olt {kind} {new}.abs, {least}\n")
            zero = "0.0"
            if sign:
                before += f"{indent}{new}.zero = call {kind} @llvm.copysign.{bits}({kind} 0.0, {kind} {value})\n"
                zero = f"{new}.zero"
            before += f"{indent}{new} = select i1 {new}.small, {kind} {zero}, {kind} {value}\n"
            arg = f"{kind} {new}"
        out.append(arg)
    return before, out


def wasm_plain(line: str, fn: str) -> str:
    """An exact constrained operation as a plain one: LLVM's wasm backend does not select them all, and wasm neither
    traps nor rounds otherwise."""
    m = CONSTRAINED_CALL.match(line)
    if m is None:
        raise Unsupported(f"{fn}: no plain form for {line.strip()}")
    indent, name, ret, op = m.groups()
    args, end = operands(line, m.end() - 1)
    dbg = re.search(r", !dbg !\d+", line[end:])
    tail = dbg.group(0) if dbg else ""
    if op in ("fcmp", "fcmps"):
        pred = re.fullmatch(r'metadata !"(\w+)"', args[2]).group(1)
        before, args = wasm_flushed(args[:2], name, indent)
        return f"{before}{indent}{name} = fcmp {pred} {args[0]}, {args[1].split()[-1]}{tail}"
    if op in WASM_CASTS:
        before, args = wasm_flushed(args[:1], name, indent, True) if op == "fpext" else ("", args)
        return f"{before}{indent}{name} = {WASM_CASTS[op]} {args[0]} to {ret}{tail}"
    if op in DOUBLE and ret == "double":
        return f"{indent}{name} = {op} {args[0]}, {args[1].split()[-1]}{tail}"
    if op in WASM_CALLS:
        kind = args[0].split()[0]
        suffix = {"float": "f32", "double": "f64"}[kind]
        before, args = wasm_flushed(args[:1], name, indent, True) if op in ("floor", "ceil") else ("", args)
        return f"{before}{indent}{name} = call {ret} @llvm.{op}.{suffix}({args[0]}){tail}"
    raise Unsupported(f"{fn}: no plain form for {op}")


def flush(line: str, i: int, used: set[str]) -> str:
    m = COMPARE.search(line)
    args, end = operands(line, m.end() - 1)
    calls = []
    for k in (0, 1):
        if "%" in args[k]:
            calls.append(f"  %nw.flush.{i}.{k} = call double @nw_fp_f64_flush({args[k]})\n")
            args[k] = f"double %nw.flush.{i}.{k}"
            used.add("nw_fp_f64_flush")
    return f"{''.join(calls)}{line[:m.end()]}{', '.join(args)}{line[end - 1:]}"


def rewrite(ir: str, fpu: bool = True, hosts: set[str] | None = None, double: bool = True,
            host_libm: bool = True) -> str:
    lines = ir.split("\n")
    defined = {m.group(1) for line in lines if (m := DEFINE.match(line))}
    used: set[str] = set()
    wasm = WASM_TRIPLE.search(ir) is not None
    fn = None

    def wrap(h: re.Match) -> str:
        if h.group(1) in defined:
            return h.group(0)
        # Windows names a string constant after its text (??_C@_03JGHBODFD@pow?$AA@): renamed as ever, but no call.
        if hosts is not None and not h.string[h.start() - 1:h.start()].isalnum():
            hosts.add(h.group(1))
        return "@nw_host_" + h.group(1)

    for i, line in enumerate(lines):
        if m := DEFINE.match(line):
            fn = m.group(1)
        elif line.startswith("}"):
            fn = None
        elif fn is not None:
            if PLAIN.search(line) or LIBM.search(line):
                raise Unsupported(f"{fn}: no software double for {line.strip()}")
            if (fpu or wasm) and PLAIN_FLOAT.search(line) or wasm and WASM_PLAIN.search(line):
                raise Unsupported(f"{fn}: no EE float for {line.strip()}")
            if fpu and SQRT in line:
                lines[i] = line = line.replace(SQRT, "@nw_fpu_sqrt(")
                used.add("nw_fpu_sqrt")
            elif wasm and SQRT in line:
                lines[i] = line = line.replace(SQRT, "@nw_rz_sqrt(")
                used.add("nw_rz_sqrt")
            if "@llvm.experimental.constrained." in line:
                lines[i] = line = rewrite_line(line, fn, used, fpu, double, wasm)
                if not double and not wasm and COMPARE.search(line):
                    lines[i] = line = flush(line, i, used)
                if wasm and "@llvm.experimental.constrained." in line:
                    lines[i] = line = wasm_plain(line, fn)
        if "@" in line and host_libm:
            host = HOST_REF.sub(wrap, LIBC.sub(r"@nw_fp_\1", line))
            if hosts is not None:
                hosts.update(TWIN.findall(line))
            if host != line and line.startswith("declare dllimport "):
                host = "declare " + host[len("declare dllimport "):]
            lines[i] = host
    if wasm:
        redirect_loose(lines, defined, loose_calls())
        give_results(lines, loose_results())
    declared = {m.group(1) for line in lines if (m := re.match(r"declare\b[^@]*@([\w.$]+)\(", line))}
    lines += [f"declare {HELPER_DECLS[n]}" for n in sorted(used - declared)]
    return "\n".join(lines)


def unit(src: str) -> str:
    """A source's name in the list of host calls: its path from the last src or gen folder on."""
    parts = Path(src).as_posix().split("/")
    start = max((i for i, p in enumerate(parts[:-1]) if p in ("src", "gen")), default=len(parts) - 1)
    return "/".join(parts[start:])


def host_sites(text: str) -> dict[str, int]:
    """The call sites of each C runtime float function in a source's text, comments left out."""
    sites: dict[str, int] = {}
    for m in HOST_SITE.finditer(COMMENT.sub(" ", text)):
        sites[m.group(1)] = sites.get(m.group(1), 0) + 1
    return sites


def host_list(path: Path = HOST_LIST) -> dict[str, dict[str, int]]:
    """The listed host calls by unit. Every entry says whether the simulation has the call, and why that holds."""
    with path.open("rb") as f:
        units = tomllib.load(f).get("unit", [])
    for u in units:
        if not isinstance(u.get("simulation"), bool) or not u.get("why"):
            raise Unsupported(f"{path.name}: {u.get('source')} needs simulation = true or false, and a why")
    return {u["source"]: dict(u["calls"]) for u in units}


def check_host(src: str, hosts: set[str], listed: dict[str, dict[str, int]]) -> None:
    """A unit's calls into the system's C library are the listed ones, name by name and site by site."""
    want = listed.get(unit(src), {})
    if not hosts and not want:
        return
    sites = host_sites(Path(src).read_text(encoding="utf-8", errors="replace"))
    found = {name: n for name, n in sites.items() if name in hosts or THROUGH.get(name) in hosts}
    # Reached through a header or a macro: no site in the text, listed as 0.
    found.update(dict.fromkeys(hosts - found.keys() - {THROUGH.get(name) for name in found}, 0))
    if found != want:
        def say(calls: dict[str, int]) -> str:
            return ", ".join(f"{name} {n}" for name, n in sorted(calls.items())) or "none"
        raise Unsupported(f"{unit(src)} calls the system's C library ({say(found)}), {HOST_LIST.name} lists "
                          f"{say(want)}. No two systems' libraries agree to the bit: the list's head says what "
                          "a new call needs")


def split(args: list[str]) -> tuple[str, str]:
    obj = src = None
    for i, a in enumerate(args[:-1]):
        if a == "-o":
            obj = args[i + 1]
        elif a == "-c":
            src = args[i + 1]
    if obj is None or src is None:
        raise SystemExit(f"softdouble: expected -o <obj> -c <src> in {args}")
    return obj, src


def main(argv: list[str]) -> int:
    # A test's own arithmetic: toward zero as the game thread's, not the EE's, and the C library's functions.
    test = argv[:1] == ["--test"]
    argv = argv[test:]
    if len(argv) < 2:
        raise SystemExit("usage: softdouble.py [--test] <clang> <args...> -o <obj> -c <src>")
    cc, args = argv[0], argv[1:]
    obj, src = split(args)
    ll = Path(obj + ".ll")
    first = []
    for i, a in enumerate(args):
        if a == "-c":
            first += ["-S", "-emit-llvm"]
        elif i > 0 and args[i - 1] == "-o":
            first.append(str(ll))
        else:
            first.append(a)
    r = subprocess.run([cc, *first])
    if r.returncode:
        return r.returncode
    hosts: set[str] = set()
    try:
        ll.write_text(rewrite(ll.read_text(encoding="utf-8"), not test and not VU0.search(Path(src).name), hosts,
                              not LIBM_UNIT.search(Path(src).as_posix()), not test), encoding="utf-8", newline="\n")
        if not test:
            check_host(src, hosts, host_list())
    except Unsupported as e:
        print(f"{src}: softdouble: {e}", file=sys.stderr)
        return 1
    opt = [a for a in args if re.fullmatch(r"-O[0-3sz]?", a)][-1:]
    codegen = [a for a in args if a.startswith(("-m", "--target", "-ffunction-sections", "-fdata-sections", "-sSUPPORT"))
               or a in ("-fPIC", "-fpic", "-fPIE", "-fpie", "-fno-pic", "-fno-pie", "-pthread")]
    r = subprocess.run([cc, *opt, *codegen, "-Wno-unused-command-line-argument", "-Xclang", "-disable-llvm-passes",
                        "-c", str(ll), "-o", obj])
    if r.returncode == 0:
        ll.unlink()
    return r.returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
