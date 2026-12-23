"""Determinism probe (local only): levels played headless from pad scripts, the game state hashed every vblank.

    determinism.py run <NuWorld> <data root> <out> [level ...] [--list FILE] [--profiles retail,nhanced] [--vblanks N] [-j N]
    determinism.py compare <out a> <out b>
    determinism.py check <NuWorld> <data root> [level ...] [...]      run twice, compare

run writes <out>/<profile>/<level>.txt (--state-hash). A list file has `<level> [<pad script> [<vblanks>]]` lines;
the pad script is a file, `auto` (the disc's recording, else the sweep) or `sweep`. Profiles: retail and nhanced (a
new settings file's game) at 60 Hz, pal103 (the PAL v1.03 game at 50 Hz). compare names, per level and profile, the
first vblank whose hashes differ and the state groups that do; two machines' <out> folders are compared the same way.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile

LEVELS = ("cold_a volcano water west_a earth avalanch coral snow jungle snow_b castle jungle_a garden farm toonarmy "
          "fire_r castle_a castle_c fire_fly western droid earth_b fire_b water_b weath_b space_b space_a cast_bug west_b "
          "cold_b weather ballsof s_balls space_r seashell airship hub").split()
PROFILES = {"retail": [], "nhanced": ["--nhanced"], "pal103": ["--revision", "1.03"]}
VBLANKS = 3000
GROUPS = ("frame", "level", "trial", "global", "game", "qseed", "rand", "player", "camera", "timers", "crates",
          "creatures")


def cases(args: argparse.Namespace) -> list[tuple[str, str, int]]:
    out = [(level, "auto", args.vblanks) for level in args.levels]
    if args.list:
        for line in Path(args.list).read_text(encoding="utf-8").splitlines():
            words = line.split("#")[0].split()
            if words:
                out.append((words[0], words[1] if len(words) > 1 else "auto",
                            int(words[2]) if len(words) > 2 else args.vblanks))
    return out or [(level, "auto", args.vblanks) for level in LEVELS]


def play(exe: str, root: str, out: Path, profile: str, case: tuple[str, str, int]) -> tuple[bool, str]:
    level, script, vblanks = case
    path = out / profile / f"{level}.txt"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.unlink(missing_ok=True)
    run = subprocess.run([exe, "--data-dir", root, "--stepped", "--hardware-speed", "off", "--boot-check", str(vblanks),
                          "--level", level, "--pad-script", script, "--state-hash", str(path), *PROFILES[profile]],
                         capture_output=True, text=True)
    lines = len(path.read_text().splitlines()) - 1 if path.exists() else 0
    ok = run.returncode == 0 and lines == vblanks
    return ok, f"{profile} {level}: {'ok' if ok else 'FAILED'} (exit {run.returncode}, {lines} of {vblanks} vblanks)\n" + (
        "" if ok else run.stderr[-1500:])


def run(exe: str, root: str, out: Path, args: argparse.Namespace) -> int:
    version = subprocess.run([exe, "--version"], capture_output=True, text=True).stdout.strip()
    out.mkdir(parents=True, exist_ok=True)
    (out / "info.txt").write_text(f"{version}\n{exe}\n{sys.platform}\n", encoding="utf-8")
    jobs = [(profile, case) for profile in args.profiles.split(",") for case in cases(args)]
    failed = 0
    with ThreadPoolExecutor(args.j) as pool:
        for ok, report in pool.map(lambda job: play(exe, root, out, *job), jobs):
            if not ok or not args.quiet:
                print(report, end="", flush=True)
            failed += not ok
    return failed


def rows(path: Path) -> list[list[str]]:
    return [line.split() for line in path.read_text().splitlines() if line and not line.startswith("#")]


def compare(a: Path, b: Path) -> int:
    differing = 0
    for dir_a in sorted(p for p in a.iterdir() if p.is_dir()):
        for file_a in sorted(dir_a.glob("*.txt")):
            name = f"{dir_a.name} {file_a.stem}"
            file_b = b / dir_a.name / file_a.name
            if not file_b.exists():
                print(f"{name}: only in {a}")
                continue
            ra, rb = rows(file_a), rows(file_b)
            first = next((i for i, (x, y) in enumerate(zip(ra, rb)) if x != y), None)
            if first is None and len(ra) == len(rb):
                print(f"{name}: equal, {len(ra)} vblanks")
                continue
            differing += 1
            if first is None:
                print(f"{name}: equal for {min(len(ra), len(rb))} vblanks, then one ends ({len(ra)} against {len(rb)})")
                continue
            groups = [GROUPS[i - 1] for i in range(1, len(ra[first])) if ra[first][i] != rb[first][i]]
            print(f"{name}: DIFFERS from vblank {ra[first][0]} (frame {ra[first][1]}): {', '.join(groups)}")
    return differing


def main() -> int:
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("run", "check"):
        p = sub.add_parser(name)
        p.add_argument("exe")
        p.add_argument("root")
        if name == "run":
            p.add_argument("out", type=Path)
        p.add_argument("levels", nargs="*")
        p.add_argument("--list")
        p.add_argument("--profiles", default="retail,nhanced")
        p.add_argument("--vblanks", type=int, default=VBLANKS)
        p.add_argument("-j", type=int, default=1)
        p.add_argument("--quiet", action="store_true")
    p = sub.add_parser("compare")
    p.add_argument("a", type=Path)
    p.add_argument("b", type=Path)
    args = ap.parse_args()
    if args.cmd != "compare":
        args.exe = str(Path(args.exe).resolve())
    if args.cmd == "run":
        return 1 if run(args.exe, args.root, args.out, args) else 0
    if args.cmd == "compare":
        return 1 if compare(args.a, args.b) else 0
    with tempfile.TemporaryDirectory() as tmp:
        failed = sum(run(args.exe, args.root, Path(tmp) / side, args) for side in ("a", "b"))
        return 1 if failed or compare(Path(tmp) / "a", Path(tmp) / "b") else 0


if __name__ == "__main__":
    sys.exit(main())
