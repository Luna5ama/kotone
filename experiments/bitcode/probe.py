"""Small Windows x64 design probe. Only loads the two fixtures built here."""
import ctypes as c
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
clang = shutil.which("clang")
if os.name != "nt" or c.sizeof(c.c_void_p) != 8 or not clang:
    raise SystemExit("Run with Windows x64 Python and LLVM Clang on PATH.")
LLVM = Path(clang).resolve().parent
TRIPLE = "x86_64-pc-windows-msvc"
lib = c.CDLL(str(LLVM / "LLVM-C.dll"))
ptr = c.c_void_p
string = c.c_char_p


def api(name, result, *args):
    fn = getattr(lib, "LLVM" + name)
    fn.restype, fn.argtypes = result, args
    return fn


def check(error):
    if error:
        msg = api("GetErrorMessage", ptr, ptr)(error)
        try:
            raise RuntimeError(c.string_at(msg).decode())
        finally:
            api("DisposeErrorMessage", None, ptr)(msg)


class Block(c.Structure):
    _fields_ = [("input", c.POINTER(c.c_float)), ("output", c.POINTER(c.c_float)),
                ("frames", c.c_uint32), ("gain", c.c_float)]


def replay(obj):
    # Feed the cached COFF object to a fresh ORC session without recompiling IR.
    jit = ptr()
    check(api("OrcCreateLLJIT", ptr, c.POINTER(ptr), ptr)(c.byref(jit), None))
    try:
        dylib = api("OrcLLJITGetMainJITDylib", ptr, ptr)(jit)
        buf = api("CreateMemoryBufferWithMemoryRangeCopy", ptr, string, c.c_size_t,
                  string)(obj, len(obj), b"probe.obj")
        check(api("OrcLLJITAddObjectFile", ptr, ptr, ptr, ptr)(jit, dylib, buf))
        addr = c.c_uint64()
        check(api("OrcLLJITLookup", ptr, ptr, c.POINTER(c.c_uint64), string)(
            jit, c.byref(addr), b"kotone_probe"))
        process = c.CFUNCTYPE(None, c.POINTER(Block))(addr.value)
        for n in (0, 1, 63, 64, 127, 128, 513):
            data = (c.c_float * (n + 1))(*(i / 64 - 1 for i in range(n + 1)))
            out = (c.c_float * (n + 1))(*([17.] * (n + 1)))
            process(c.byref(Block(data, out, n, .375)))
            if out[:n] != [x * .375 for x in data[:n]] or out[n] != 17.:
                raise ValueError(f"incorrect output or overrun for {n} frames")
    finally:
        check(api("OrcDisposeLLJIT", ptr, ptr)(jit))


def with_host_attributes(data):
    # These two known kernels are scalar and portable within this target. Never
    # strip requirements from third-party SIMD functions or arbitrary bitcode.
    module = ptr()
    src = api("CreateMemoryBufferWithMemoryRangeCopy", ptr, string, c.c_size_t,
              string)(data, len(data), b"probe.bc")
    try:
        if api("ParseBitcode2", c.c_int, ptr, c.POINTER(ptr))(src, c.byref(module)):
            raise ValueError("incompatible LLVM bitcode")
        fn = api("GetNamedFunction", ptr, ptr, string)(module, b"kotone_probe")
        if not fn:
            raise ValueError("missing entry point")
        for name, source in [(b"target-cpu", "GetHostCPUName"), (b"tune-cpu", "GetHostCPUName"),
                             (b"target-features", "GetHostCPUFeatures")]:
            value = api(source, ptr)()
            try:
                api("RemoveStringAttributeAtIndex", None, ptr, c.c_uint, string, c.c_uint)(
                    fn, -1, name, len(name))
                api("AddTargetDependentFunctionAttr", None, ptr, string, string)(
                    fn, name, c.string_at(value))
            finally:
                api("DisposeMessage", None, ptr)(value)
        buf = api("WriteBitcodeToMemoryBuffer", ptr, ptr)(module)
        try:
            return c.string_at(api("GetBufferStart", ptr, ptr)(buf),
                               api("GetBufferSize", c.c_size_t, ptr)(buf))
        finally:
            api("DisposeMemoryBuffer", None, ptr)(buf)
    finally:
        if module:
            api("DisposeModule", None, ptr)(module)
        api("DisposeMemoryBuffer", None, ptr)(src)


def run(work):
    def command(*args):
        return subprocess.check_output(args, cwd=work, text=True)
    clang_info = command("clang", "--version")
    rust_info = command("rustc", "-vV")
    print(clang_info.splitlines()[0], rust_info, flush=True)
    if "host: " + TRIPLE not in rust_info or "Target: " + TRIPLE not in clang_info:
        raise SystemExit("This experiment targets native Windows x64 MSVC only.")
    for component in ("TargetInfo", "Target", "TargetMC", "AsmPrinter"):
        api("InitializeX86" + component, None)()
    command("clang++", "--target=" + TRIPLE, "-O1", "-ffp-contract=off", "-emit-llvm",
            "-c", HERE / "gain.cpp", "-o", "cpp.bc")
    command("rustc", "--edition=2024", "--target", TRIPLE, "--crate-type=lib",
            "-Cpanic=abort", "-Copt-level=1", "-Ccodegen-units=1", "--emit=llvm-bc",
            HERE / "gain.rs", "-o", "rust.bc")
    for lang in ("cpp", "rust"):
        objects = []
        bitcode = work / (lang + ".bc")
        tuned = work / (lang + "-host.bc")
        tuned.write_bytes(with_host_attributes(bitcode.read_bytes()))
        for cpu in ("x86-64", "native", "host-attrs"):
            path = work / f"{lang}-{cpu}.obj"
            command("clang", "--target=" + TRIPLE, "-O3",
                    "-march=" + ("native" if cpu == "host-attrs" else cpu),
                    "-x", "ir", "-c", tuned if cpu == "host-attrs" else bitcode, "-o", path)
            asm = command("llvm-objdump", "-d", "--no-show-raw-insn", path)
            ops = sorted(set(re.findall(r"\b(v?mul(?:ps|ss))\b", asm)))
            registers = sorted(set(re.findall(r"\b([xyz]mm)\d+", asm)))
            obj = path.read_bytes()
            for _ in range(2):
                replay(obj)
            print(lang, cpu, ops, registers, "7 lengths x 2 ORC sessions passed", flush=True)
            objects.append(asm.split("file format")[-1])
        print(lang, "native flag changed code", objects[0] != objects[1],
              "host attributes changed code", objects[0] != objects[2])


if __name__ == "__main__":
    if "VELA_RUN_DIR" in os.environ:
        run(Path(os.environ["VELA_RUN_DIR"]))
    else:
        with tempfile.TemporaryDirectory() as folder:
            run(Path(folder))
