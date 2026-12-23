import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
import softdouble as tool  # noqa: E402

MD = 'metadata !"round.tonearest", metadata !"fpexcept.maytrap"'


def fn(*body: str, name: str = "f") -> str:
    return "\n".join([f"define dso_local float @{name}(float %0, i64 %1) #0 {{", *body, "}"])


class Rewrite(unittest.TestCase):
    def test_double_arithmetic_and_conversions(self):
        ir = fn('  %3 = tail call double @llvm.experimental.constrained.fpext.f64.f32(float %0, '
                'metadata !"fpexcept.maytrap") #9',
                "  %4 = tail call double @llvm.experimental.constrained.fmul.f64(double %3, double 1.000000e-01, "
                f"{MD}) #9, !dbg !12",
                f"  %5 = tail call float @llvm.experimental.constrained.fptrunc.f32.f64(double %4, {MD}) #9",
                f"  %6 = tail call float @llvm.experimental.constrained.sitofp.f32.i64(i64 %1, {MD}) #9",
                f"  %7 = tail call float @llvm.experimental.constrained.fadd.f32(float %5, float %6, {MD}) #9",
                "  ret float %7")
        out = tool.rewrite(ir, fpu=False)
        self.assertIn("@llvm.experimental.constrained.fpext.f64.f32(", out)
        self.assertIn("%4 = tail call double @nw_sd_mul(double %3, double 1.000000e-01) #9, !dbg !12", out)
        self.assertIn("%5 = tail call float @nw_sd_to_f32(double %4) #9", out)
        self.assertIn("%6 = tail call float @nw_sd_s64_to_f32(i64 %1) #9", out)
        self.assertIn("@llvm.experimental.constrained.fadd.f32(float %5", out)
        self.assertIn("declare double @nw_sd_mul(double, double)", out)
        self.assertIn("declare float @nw_sd_to_f32(double)", out)
        self.assertEqual(out.count("declare"), 3)

    def test_newlib_keeps_its_double_arithmetic(self):
        body = [f"  %{i} = tail call double @llvm.experimental.constrained.{op}.f64(double %a, double %b, {MD}) #9"
                for i, op in enumerate(("fadd", "fsub", "fmul", "fdiv"), 3)]
        ir = fn(*body, "  ret float %0")
        self.assertEqual(tool.rewrite(ir, double=False), ir)
        self.assertEqual(tool.rewrite(ir).count("@nw_sd_"), 8)
        less = fn("  %3 = tail call i1 @llvm.experimental.constrained.fcmps.f64(double %a, double 0.000000e+00, "
                  'metadata !"olt", metadata !"fpexcept.maytrap") #9')
        self.assertEqual(tool.rewrite(less), less)
        out = tool.rewrite(less, double=False)
        self.assertIn("  %nw.flush.1.0 = call double @nw_fp_f64_flush(double %a)\n  %3 = tail call i1 ", out)
        self.assertIn('.fcmps.f64(double %nw.flush.1.0, double 0.000000e+00, metadata !"olt", metadata ', out)
        trunc = fn(f"  %3 = tail call float @llvm.experimental.constrained.fptrunc.f32.f64(double %a, {MD}) #9")
        self.assertIn("@nw_sd_to_f32(double %a)", tool.rewrite(trunc, double=False))
        self.assertTrue(tool.LIBM_UNIT.search("gen/sdk/newlib/libm/math/s_sin.wrap.c"))
        self.assertFalse(tool.LIBM_UNIT.search("gen/sdk/newlib/libc/stdlib/rand.wrap.c"))

    def test_float_arithmetic_goes_through_the_ee_fpu(self):
        ir = fn(f"  %3 = tail call float @llvm.experimental.constrained.fadd.f32(float %0, float 1.0, {MD}) #9",
                f"  %4 = tail call float @llvm.experimental.constrained.fsub.f32(float %3, float %0, {MD}) #9",
                f"  %5 = tail call float @llvm.experimental.constrained.fdiv.f32(float %4, float 3.0, {MD}) #9",
                f"  %6 = tail call float @llvm.experimental.constrained.sqrt.f32(float %5, {MD}) #9",
                f"  %7 = tail call float @llvm.experimental.constrained.fmul.f32(float %6, float %6, {MD}) #9",
                "  %8 = tail call float @llvm.sqrt.f32(float %7), !dbg !44",
                "  ret float %8")
        out = tool.rewrite(ir)
        self.assertIn("%3 = tail call float @nw_fpu_add(float %0, float 1.0) #9", out)
        self.assertIn("%4 = tail call float @nw_fpu_sub(float %3, float %0) #9", out)
        self.assertIn("%5 = tail call float @nw_fpu_div(float %4, float 3.0) #9", out)
        self.assertIn("%6 = tail call float @nw_fpu_sqrt(float %5) #9", out)
        self.assertIn("@llvm.experimental.constrained.fmul.f32(float %6", out)
        self.assertIn("%8 = tail call float @nw_fpu_sqrt(float %7), !dbg !44", out)
        self.assertIn("declare float @nw_fpu_sqrt(float)", out)
        self.assertEqual(out.count("declare"), 4)
        self.assertEqual(tool.rewrite(ir, fpu=False), ir)
        self.assertTrue(tool.VU0.search("nuvecvu0.c") and not tool.VU0.search("vehicle.wrap.c"))

    def test_float_operations_the_ee_fpu_cannot_take_fail(self):
        for line in (f"  %3 = tail call <4 x float> @llvm.experimental.constrained.fadd.v4f32(<4 x float> %a, "
                     f"<4 x float> %b, {MD})",
                     "  %3 = fdiv float 1.0, 3.0",
                     "  %3 = tail call <4 x float> @llvm.sqrt.v4f32(<4 x float> %a)"):
            with self.subTest(line=line), self.assertRaises(tool.Unsupported):
                tool.rewrite(fn(line, "  ret float %0"))

    def test_exact_double_operations_stay(self):
        ir = fn("  %3 = tail call i1 @llvm.experimental.constrained.fcmps.f64(double 1.0, double 2.0, "
                'metadata !"olt", metadata !"fpexcept.maytrap") #9',
                f"  %4 = tail call double @llvm.experimental.constrained.sitofp.f64.i32(i32 7, {MD}) #9",
                "  %5 = tail call double @llvm.experimental.constrained.floor.f64(double %4, "
                'metadata !"fpexcept.maytrap")',
                "  %6 = tail call float @llvm.experimental.constrained.fmul.f32(float %0, float %0, "
                f"{MD})",
                f"  %7 = tail call float @llvm.experimental.constrained.sitofp.f32.i16(i16 7, {MD})",
                "  ret float %0")
        self.assertEqual(tool.rewrite(ir), ir)

    def test_what_processors_answer_differently_goes_through_helpers(self):
        maytrap = 'metadata !"fpexcept.maytrap"'
        ir = fn(f"  %3 = tail call i32 @llvm.experimental.constrained.fptosi.i32.f32(float %0, {maytrap}) #9, !dbg !5",
                f"  %4 = tail call i32 @llvm.experimental.constrained.fptoui.i32.f64(double 3.0, {maytrap}) #9",
                f"  %5 = tail call i8 @llvm.experimental.constrained.fptoui.i8.f32(float %0, {maytrap}) #9",
                f"  %6 = tail call i16 @llvm.experimental.constrained.fptosi.i16.f32(float %0, {maytrap}) #9",
                f"  %7 = tail call float @llvm.experimental.constrained.minnum.f32(float %0, float 1.0, {maytrap}) #9",
                f"  %8 = tail call double @llvm.experimental.constrained.maxnum.f64(double 1.0, double 2.0, {maytrap})",
                "  %9 = tail call float @sqrtf(float noundef %7) #9",
                "  %10 = tail call i32 @lroundf(float noundef %9) #9",
                "  ret float %9") + "\ndeclare dllimport float @sqrtf(float noundef) local_unnamed_addr #1"
        for fpu in (True, False):
            with self.subTest(fpu=fpu):
                out = tool.rewrite(ir, fpu)
                self.assertIn("%3 = tail call i32 @nw_fp_f32_s32(float %0) #9, !dbg !5", out)
                self.assertIn("%4 = tail call i32 @nw_fp_f64_u32(double 3.0) #9", out)
                self.assertIn("%5 = tail call i8 @nw_fp_f32_i8(float %0) #9", out)
                self.assertIn("%6 = tail call i16 @nw_fp_f32_i16(float %0) #9", out)
                self.assertIn("%7 = tail call float @nw_fp_f32_min(float %0, float 1.0) #9", out)
                self.assertIn("%8 = tail call double @nw_fp_f64_max(double 1.0, double 2.0)", out)
                self.assertIn("%9 = tail call float @nw_fp_sqrtf(float noundef %7) #9", out)
                self.assertIn("declare float @nw_fp_sqrtf(float noundef)", out)
                self.assertIn("%10 = tail call i32 @nw_fp_lroundf(float noundef %9) #9", out)
                self.assertIn("declare i16 @nw_fp_f32_i16(float)", out)
                self.assertNotIn("constrained", out)

    def test_unsupported_double_operations_fail(self):
        for line in (f"  %3 = tail call double @llvm.experimental.constrained.sqrt.f64(double 2.0, {MD})",
                     f"  %3 = tail call double @llvm.experimental.constrained.sitofp.f64.i64(i64 %1, {MD})",
                     f"  %3 = tail call <2 x double> @llvm.experimental.constrained.fadd.v2f64(<2 x double> %a, "
                     f"<2 x double> %b, {MD})",
                     "  %3 = fadd double 1.0, 2.0",
                     "  %3 = fptrunc double 1.0 to float",
                     "  %3 = fptosi float %0 to i32",
                     "  %3 = tail call float @llvm.minnum.f32(float %0, float 1.0)",
                     f"  %3 = tail call i64 @llvm.experimental.constrained.lround.i64.f32(float %0, {MD})",
                     f"  %3 = tail call float @llvm.experimental.constrained.maximum.f32(float %0, float %0, {MD})",
                     "  %3 = tail call <2 x i32> @llvm.experimental.constrained.fptosi.v2i32.v2f32(<2 x float> %a, "
                     f"{MD})",
                     f"  %3 = tail call float @llvm.experimental.constrained.pow.f32(float %0, float %0, {MD})"):
            with self.subTest(line=line), self.assertRaises(tool.Unsupported):
                tool.rewrite(fn(line, "  ret float %0"))

    def test_host_runtime_calls_go_through_wrappers(self):
        ir = "\n".join([fn("  %3 = tail call float @powf(float %0, float 2.0) #9",
                           "  %4 = tail call double @atof(ptr @s) #9",
                           "  store ptr @fmodf, ptr @table",
                           "  %5 = tail call float @powf2(float %0) #9",
                           "  ret float %3"),
                        "declare float @powf(float noundef, float noundef) local_unnamed_addr #1"])
        out = tool.rewrite(ir)
        self.assertIn("@nw_host_powf(float %0, float 2.0)", out)
        self.assertIn("@nw_host_atof(ptr @s)", out)
        self.assertIn("store ptr @nw_host_fmodf", out)
        self.assertIn("@powf2(float %0)", out)
        self.assertIn("declare float @nw_host_powf(", out)

    def test_wrapped_runtime_declarations_are_not_imported(self):
        ir = "\n".join([fn("  %3 = tail call float @powf(float %0, float 2.0) #9", "  ret float %3"),
                        "declare dllimport float @powf(float noundef, float noundef) local_unnamed_addr #1",
                        "declare dllimport i32 @puts(ptr noundef) local_unnamed_addr #1"])
        out = tool.rewrite(ir)
        self.assertIn("declare float @nw_host_powf(float noundef, float noundef)", out)
        self.assertIn("declare dllimport i32 @puts(ptr noundef)", out)

    def test_a_unit_defining_a_runtime_name_keeps_it(self):
        ir = fn("  ret float %0", name="atof") + "\n" + fn("  %3 = call double @atof(ptr null)", "  ret float %0")
        self.assertNotIn("nw_host_atof", tool.rewrite(ir))

    def test_wasm_rounds_singles_toward_zero_by_call(self):
        # WebAssembly has one rounding mode, to nearest: what the VU0's MXCSR does on the desktop is a call there.
        ir = 'target triple = "wasm32-unknown-emscripten"\n' + fn(
            f"  %3 = tail call float @llvm.experimental.constrained.fmul.f32(float %0, float 2.5, {MD}) #9",
            f"  %4 = tail call float @llvm.experimental.constrained.fadd.f32(float %3, float %0, {MD}) #9",
            "  %5 = fneg float %4",
            "  ret float %5")
        out = tool.rewrite(ir, fpu=False)
        self.assertIn("%3 = tail call float @nw_rz_mul(float %0, float 2.5)", out)
        self.assertIn("%4 = tail call float @nw_rz_add(float %3, float %0)", out)
        self.assertIn("%5 = fneg float %4", out)

    def test_wasm_compares_denormals_as_zero(self):
        ir = 'target triple = "wasm32-unknown-emscripten"\n' + fn(
            f'  %3 = tail call i1 @llvm.experimental.constrained.fcmps.f32(float %0, float %1, metadata !"olt", {MD}) #9',
            f'  %4 = tail call i1 @llvm.experimental.constrained.fcmps.f32(float %0, float 1.000000e+00, metadata !"olt", {MD}) #9',
            f'  %5 = tail call i1 @llvm.experimental.constrained.fcmp.f64(double %2, double 0.000000e+00, metadata !"oeq", {MD}) #9',
            "  ret float %0")
        out = tool.rewrite(ir)
        self.assertIn("%nw.3.0 = select i1 %nw.3.0.small, float 0.0, float %0", out)
        self.assertIn("%3 = fcmp olt float %nw.3.0, %nw.3.1", out)
        self.assertIn("%4 = fcmp olt float %0, 1.000000e+00", out)
        self.assertIn("%5 = fcmp oeq double %nw.5.0, 0.000000e+00", out)

    def test_split(self):
        self.assertEqual(tool.split(["-O3", "-MD", "-MT", "a.obj", "-MF", "a.d", "-o", "a.obj", "-c", "a.c"]),
                         ("a.obj", "a.c"))


class HostCalls(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.src = Path(self.tmp.name) / "src" / "gameplay" / "a.c"
        self.src.parent.mkdir(parents=True)
        self.src.write_text("/* sinf(x) once drew this */\nfloat f(float x) { return cosf(x) + cosf (2 * x); }\n"
                            "// powf(x, y)\nfloat g(struct s *p) { return p->sinf(1) + q.sinf(2) + atof(t); }\n")

    def tearDown(self):
        self.tmp.cleanup()

    def test_rewrite_names_the_host_calls(self):
        ir = "\n".join([fn("  %3 = tail call float @powf(float %0, float 2.0) #9",
                           "  store ptr @fmodf, ptr @table",
                           "  %4 = tail call float @_hypotf(float %0, float %0) #9",
                           "  %5 = tail call float @sinf(float %0) #9",
                           '  store ptr @"??_C@_03JGHBODFD@pow?$AA@", ptr @name',
                           '  store ptr @"??_C@_06KKMLBDFA@_hypot?$AA@", ptr @name',
                           "  ret float %3"),
                        fn("  ret float %0", name="sinf"),
                        "declare float @powf(float noundef, float noundef) local_unnamed_addr #1"])
        hosts: set[str] = set()
        self.assertEqual(tool.rewrite(ir, hosts=hosts), tool.rewrite(ir))
        self.assertIn('@"??_C@_03JGHBODFD@nw_host_pow?$AA@"', tool.rewrite(ir))
        self.assertEqual(hosts, {"powf", "fmodf", "hypotf"})

    def test_a_unit_is_named_from_its_src_or_gen_folder(self):
        self.assertEqual(tool.unit("C:/w/nuworld/src/gameplay/jetpack.c"), "src/gameplay/jetpack.c")
        self.assertEqual(tool.unit("/src/src/port/scene.c"), "src/port/scene.c")
        self.assertEqual(tool.unit("/src/build/release/gen/nucore/nufpar.wrap.c"), "gen/nucore/nufpar.wrap.c")
        self.assertEqual(tool.unit("a.c"), "a.c")

    def test_call_sites_are_counted_in_the_text(self):
        self.assertEqual(tool.host_sites(self.src.read_text()), {"cosf": 2, "atof": 1})

    def test_listed_calls_pass(self):
        listed = {"src/gameplay/a.c": {"cosf": 2, "atof": 1}}
        tool.check_host(str(self.src), {"cosf", "atof"}, listed)
        tool.check_host(str(self.src), {"cosf", "strtod"}, listed)
        tool.check_host(str(self.src.with_name("b.c")), set(), listed)

    def test_calls_off_the_list_fail(self):
        for hosts, listed in (({"cosf", "atof"}, {}),
                              ({"cosf", "atof"}, {"src/gameplay/a.c": {"cosf": 1, "atof": 1}}),
                              ({"cosf", "atof"}, {"src/gameplay/a.c": {"cosf": 2}}),
                              ({"cosf", "atof", "tanf"}, {"src/gameplay/a.c": {"cosf": 2, "atof": 1}}),
                              ({"cosf"}, {"src/gameplay/a.c": {"cosf": 2, "atof": 1}}),
                              (set(), {"src/gameplay/a.c": {"cosf": 2}})):
            with self.subTest(hosts=hosts, listed=listed), self.assertRaises(tool.Unsupported):
                tool.check_host(str(self.src), hosts, listed)
        with self.assertRaisesRegex(tool.Unsupported, r"a\.c calls .*\(atof 1, cosf 2, tanf 0\), .* lists none"):
            tool.check_host(str(self.src), {"cosf", "atof", "tanf"}, {})

    def test_an_entry_says_whether_the_simulation_has_it(self):
        path = Path(self.tmp.name) / "list.toml"
        entry = '[[unit]]\nsource = "src/a.c"\ncalls = { cosf = 2 }\n'
        path.write_text(entry + 'simulation = false\nwhy = "draws"\n')
        self.assertEqual(tool.host_list(path), {"src/a.c": {"cosf": 2}})
        for rest in ('why = "draws"\n', "simulation = false\n", 'simulation = "no"\nwhy = "draws"\n'):
            path.write_text(entry + rest)
            with self.subTest(rest=rest), self.assertRaises(tool.Unsupported):
                tool.host_list(path)

    def test_the_list_matches_the_sources(self):
        for source, calls in tool.host_list().items():
            if (REPO / source).exists():
                sites = tool.host_sites((REPO / source).read_text(encoding="utf-8"))
                self.assertEqual({name: sites.get(name, 0) for name in calls}, calls, source)


if __name__ == "__main__":
    unittest.main()
