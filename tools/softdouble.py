#!/usr/bin/env python3
"""Compiler launcher: double arithmetic and C runtime float calls go through src/hle/eedouble.c."""
from __future__ import annotations

import re
import subprocess
import sys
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
}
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
# Exact in any rounding.
EXACT = {"fpext", "fcmp", "fcmps", "fptosi", "fptoui", "floor", "ceil", "trunc", "round", "roundeven", "maxnum",
         "minnum", "maximum", "minimum", "lround", "llround"}
EXACT_INT = re.compile(r"f64\.i(8|16|32)$")
PLAIN = re.compile(r"=\s*(?:f(?:add|sub|mul|div|rem)\b[^=]*\bdouble\b|frem\b|fptrunc\s+(?:<[^>]*>\s*)?double\b|"
                   r"[su]itofp\s+(?:<[^>]*>\s*)?i64\b)")
# Lowered to C runtime calls after the rewrite.
LIBM = re.compile(r"@llvm\.(?:experimental\.constrained\.)?(?:sin|cos|tan|asin|acos|atan|atan2|sinh|cosh|tanh|exp|"
                  r"exp2|exp10|log|log2|log10|pow|powi|frem)\.")
DEFINE = re.compile(r"^define\b[^@]*@\"?([\w.$]+)\"?\(")
# Called as nw_host_<name>.
HOST_FP = ("sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh", "exp", "exp2", "expm1",
           "log", "log2", "log10", "log1p", "pow", "fmod", "remainder", "cbrt", "hypot")
HOST = {*HOST_FP, *(f + "f" for f in HOST_FP), "atof", "strtod", "strtof"}
HOST_REF = re.compile(r"@(" + "|".join(sorted(HOST, key=len, reverse=True)) + r")(?![\w.$])")


FPU = {"fadd", "fsub", "fdiv", "sqrt"}
PLAIN_FLOAT = re.compile(r"=\s*f(?:add|sub|div)\b[^=]*\bfloat\b|@llvm\.sqrt\.v\d+f32\(")
SQRT = "@llvm.sqrt.f32("
VU0 = re.compile(r"vu0", re.I)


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


def rewrite_line(line: str, fn: str, used: set[str], fpu: bool = True, wasm: bool = False) -> str:
    out, pos = [], 0
    for m in CONSTRAINED.finditer(line):
        op, over = m.group(1), m.group(2)
        helper = HELPERS.get((op, over))
        if wasm:
            helper = WASM_HELPERS.get((op, over)) or (not fpu and WASM_VU0_HELPERS.get((op, over))) or helper
            if helper is None and op in WASM_SINGLE and "f32" in over and not EXACT_SMALL.search(over):
                raise Unsupported(f"{fn}: no EE float for {op}.{over}")
        elif helper is not None and over == "f32" and not fpu:
            continue
        if helper is None:
            if fpu and op in FPU and over.endswith("f32"):
                raise Unsupported(f"{fn}: no EE float for {op}.{over}")
            if "f64" in over and op not in EXACT and not (op in ("sitofp", "uitofp") and EXACT_INT.search(over)):
                raise Unsupported(f"{fn}: no software double for {op}.{over}")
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
WASM_CALLS = {"floor", "ceil", "trunc", "round", "maxnum", "minnum"}


def wasm_plain(line: str, fn: str) -> str:
    """An exact constrained operation as a plain one: LLVM's wasm backend does not select them all, and wasm neither
    traps nor rounds otherwise. Conversions below 32 bits and to unsigned wrap as x86's do."""
    m = CONSTRAINED_CALL.match(line)
    if m is None:
        raise Unsupported(f"{fn}: no plain form for {line.strip()}")
    indent, name, ret, op = m.groups()
    args, end = operands(line, m.end() - 1)
    dbg = re.search(r", !dbg !\d+", line[end:])
    tail = dbg.group(0) if dbg else ""
    if op in ("fcmp", "fcmps"):
        pred = re.fullmatch(r'metadata !"(\w+)"', args[2]).group(1)
        return f"{indent}{name} = fcmp {pred} {args[0]}, {args[1].split()[-1]}{tail}"
    if op in WASM_CASTS:
        return f"{indent}{name} = {WASM_CASTS[op]} {args[0]} to {ret}{tail}"
    if op in ("fptosi", "fptoui") and ret in ("i8", "i16", "i32", "i64"):
        wide = "i64" if ret == "i64" or (op, ret) == ("fptoui", "i32") else "i32"
        if wide == ret:
            return f"{indent}{name} = {op} {args[0]} to {ret}{tail}"
        return (f"{indent}%nw.{name[1:]} = fptosi {args[0]} to {wide}{tail}\n"
                f"{indent}{name} = trunc {wide} %nw.{name[1:]} to {ret}{tail}")
    if op == "lround":
        kind = {"float": "f32", "double": "f64"}[args[0].split()[0]]
        return f"{indent}{name} = call {ret} @llvm.lround.{ret}.{kind}({args[0]}){tail}"
    if op in WASM_CALLS:
        kind = args[0].split()[0]
        n = 2 if op in ("maxnum", "minnum") else 1
        suffix = {"float": "f32", "double": "f64"}[kind]
        return f"{indent}{name} = call {ret} @llvm.{op}.{suffix}({', '.join(args[:n])}){tail}"
    raise Unsupported(f"{fn}: no plain form for {op}")


def rewrite(ir: str, fpu: bool = True, host_libm: bool = True) -> str:
    lines = ir.split("\n")
    defined = {m.group(1) for line in lines if (m := DEFINE.match(line))}
    used: set[str] = set()
    wasm = WASM_TRIPLE.search(ir) is not None
    fn = None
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
                lines[i] = line = rewrite_line(line, fn, used, fpu, wasm)
                if wasm and "@llvm.experimental.constrained." in line:
                    lines[i] = line = wasm_plain(line, fn)
        if "@" in line and host_libm:
            host = HOST_REF.sub(lambda h: h.group(0) if h.group(1) in defined else "@nw_host_" + h.group(1), line)
            if host != line and line.startswith("declare dllimport "):
                host = "declare " + host[len("declare dllimport "):]
            lines[i] = host
    if wasm:
        redirect_loose(lines, defined, loose_calls())
        give_results(lines, loose_results())
    declared = {m.group(1) for line in lines if (m := re.match(r"declare\b[^@]*@([\w.$]+)\(", line))}
    lines += [f"declare {HELPER_DECLS[n]}" for n in sorted(used - declared)]
    return "\n".join(lines)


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
    try:
        ll.write_text(rewrite(ll.read_text(encoding="utf-8"), not test and not VU0.search(Path(src).name), not test),
                      encoding="utf-8", newline="\n")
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
