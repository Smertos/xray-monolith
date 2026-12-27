#!/usr/bin/env python3
"""Cross-compile Windows x64 programs on Linux with Clang, LLD and LLVM sources.

No MinGW and no Microsoft SDK, CRT or Visual Studio file is used. See README.md.

  build.py [--container] [sysroot] [test]

sysroot  download the pinned sources and build _build/windows/sysroot
test     check the sysroot and run its tests under Wine

Without a command, sysroot runs. --container does the same in the pinned container.
"""
import argparse, bisect, concurrent.futures, hashlib, os, pathlib, re, shutil, subprocess, sys, tarfile, urllib.request

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
OUT = REPO / "_build/windows"
SYSROOT = OUT / "sysroot"
CACHE = pathlib.Path(os.environ.get("XRAY_DOWNLOAD_CACHE")
                     or pathlib.Path(os.environ.get("XDG_CACHE_HOME", "~/.cache")).expanduser() / "xray-monolith/downloads")
JOBS = min(4, os.cpu_count() or 1)

# Windows 10 1903. Older versions ignore the UTF-8 code page in our manifest.
MINIMUM_BUILD = 18362
# DLLs that we ship.
OUR_DLLS = {"sdl3.dll", "dxcompiler.dll"}

LLVM_VERSION = "23.1.7"
# name: (official URL, SHA-256)
DOWNLOADS = {
    "llvm": (f"https://github.com/llvm/llvm-project/releases/download/llvmorg-{LLVM_VERSION}/llvm-project-{LLVM_VERSION}.src.tar.xz",
             "dad1251bcc0b96000c6dc68097b571b7de9794cb77c30c0adbd35d297de6923c"),
}
LLVM_PARTS = ("libcxx/include/", "libcxx/src/", "libcxx/vendor/", "libcxxabi/include/", "libcxxabi/src/",
              "libunwind/include/", "libunwind/src/", "compiler-rt/lib/builtins/", "libc/", "LICENSE.TXT")


def run(*command, **options):
    return subprocess.run([str(part) for part in command], check=True, **options)


def fetch(name):
    """Return the cached file. Download it only when it is missing, and always check its hash."""
    url, expected = DOWNLOADS[name]
    path = CACHE / url.rsplit("/", 1)[1]
    if not path.exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        print(f"downloading {url}", flush=True)
        partial = path.with_name(path.name + ".part")
        with urllib.request.urlopen(url) as source, open(partial, "wb") as target:
            shutil.copyfileobj(source, target)
        partial.rename(path)
    with open(path, "rb") as file:
        actual = hashlib.file_digest(file, "sha256").hexdigest()
    if actual != expected:
        sys.exit(f"{path}: SHA-256 is {actual}, expected {expected}. Delete the file and try again.")
    return path


def unpack_llvm():
    target = OUT / f"llvm-{LLVM_VERSION}"
    if not target.exists():
        archive, partial = fetch("llvm"), target.with_suffix(".part")
        shutil.rmtree(partial, ignore_errors=True)
        with tarfile.open(archive) as tar:
            def wanted(member, path):
                name = member.name.partition("/")[2]
                return tarfile.data_filter(member.replace(name=name), path) if name.startswith(LLVM_PARTS) else None
            tar.extractall(partial, filter=wanted)
        partial.rename(target)
    return target


# The settings that LLVM's CMake build would write for this target.
CONFIG_SITE = {
    "_LIBCPP_ABI_VERSION": 1, "_LIBCPP_ABI_NAMESPACE": "__1", "_LIBCPP_ABI_FORCE_ITANIUM": 0,
    "_LIBCPP_ABI_FORCE_MICROSOFT": 0, "_LIBCPP_HAS_THREADS": 1, "_LIBCPP_HAS_MONOTONIC_CLOCK": 1,
    "_LIBCPP_HAS_MUSL_LIBC": 0, "_LIBCPP_HAS_THREAD_API_PTHREAD": 0, "_LIBCPP_HAS_THREAD_API_EXTERNAL": 0,
    "_LIBCPP_HAS_THREAD_API_WIN32": 1, "_LIBCPP_HAS_THREAD_API_C11": 0, "_LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS": "",
    "_LIBCXXABI_DISABLE_VISIBILITY_ANNOTATIONS": "", "_LIBCPP_HAS_VENDOR_AVAILABILITY_ANNOTATIONS": 0,
    "_LIBCPP_NO_VCRUNTIME": "", "_LIBCPP_HAS_FILESYSTEM": 1, "_LIBCPP_HAS_RANDOM_DEVICE": 1,
    "_LIBCPP_HAS_LOCALIZATION": 1, "_LIBCPP_HAS_UNICODE": 1, "_LIBCPP_HAS_WIDE_CHARACTERS": 1,
    "_LIBCPP_HAS_TIME_ZONE_DATABASE": 0, "_LIBCPP_INSTRUMENTED_WITH_ASAN": 0, "_LIBCPP_PSTL_BACKEND_STD_THREAD": "",
    "_LIBCPP_HARDENING_MODE_DEFAULT": "_LIBCPP_HARDENING_MODE_NONE", "_LIBCPP_ASSERTION_SEMANTIC_DEFAULT": "_LIBCPP_ASSERTION_SEMANTIC_HARDENING_DEPENDENT",
    "_LIBCPP_LIBC_PICOLIBC": 0, "_LIBCPP_LIBC_NEWLIB": 0, "_LIBCPP_LIBC_LLVM_LIBC": 0,
}

BUILTINS = """muldc3 mulsc3 divdc3 divsc3 divti3 modti3 udivti3 umodti3 udivmodti4 multi3 mulodi4 muloti4 popcountdi2 clzdi2
 ctzdi2 fixunsdfti fixdfti fixsfti fixunssfti floattidf floattisf floatuntidf floatuntisf truncdfhf2 truncsfhf2 extendhfsf2""".split()
UNWIND = ["Unwind-seh.cpp", "libunwind.cpp", "UnwindLevel1.c", "UnwindLevel1-gcc-ext.c", "UnwindRegistersRestore.S", "UnwindRegistersSave.S"]
CXXABI = """abort_message cxa_aux_runtime cxa_default_handlers cxa_demangle cxa_exception cxa_exception_storage cxa_guard cxa_handlers
 cxa_personality cxa_vector cxa_virtual fallback_malloc private_typeinfo stdlib_exception stdlib_new_delete
 stdlib_stdexcept stdlib_typeinfo""".split()


def write(path, text):
    """Keep the time stamp of an unchanged file, so that Ninja does not rebuild."""
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def sync(source, target, others=()):
    """Copy a folder. Delete what the source does not have, except the others."""
    wanted = {path.relative_to(source) for path in source.rglob("*") if path.is_file()}
    for name in wanted:
        path, copy = source / name, target / name
        if not copy.exists() or copy.read_bytes() != path.read_bytes():
            copy.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, copy)
    for copy in list(target.rglob("*")):
        name = copy.relative_to(target)
        if copy.is_file() and name not in wanted and not any(name.is_relative_to(other) for other in others):
            copy.unlink()


def check_compiler():
    version = subprocess.run(["clang", "-dumpversion"], capture_output=True, text=True).stdout.strip()
    if version.split(".")[0] != LLVM_VERSION.split(".")[0]:
        sys.exit(f"clang {version or 'is missing'}; Clang {LLVM_VERSION.split('.')[0]} is needed. Use --container.")
    for tool in ("ld.lld", "llvm-ar", "llvm-dlltool", "llvm-rc", "ninja"):
        if not shutil.which(tool):
            sys.exit(f"{tool} is missing. Install lld, llvm and ninja, or use --container.")


def build_sysroot():
    check_compiler()
    llvm, build = unpack_llvm(), OUT / "sysroot-build"
    cxx_include = SYSROOT / "include/c++/v1"
    sync(HERE / "sysroot/include", SYSROOT / "include", ["c++"])
    sync(llvm / "libcxx/include", cxx_include, ["cxxabi.h", "__cxxabi_config.h", "__config_site", "__assertion_handler"])
    for name in ("cxxabi.h", "__cxxabi_config.h"):
        write(cxx_include / name, (llvm / "libcxxabi/include" / name).read_text())
    write(cxx_include / "__config_site", "#pragma once\n" + "".join(f"#define {k} {v}\n" for k, v in CONFIG_SITE.items()))
    write(cxx_include / "__assertion_handler", (llvm / "libcxx/vendor/llvm/default_assertion_handler.in").read_text())
    write(SYSROOT / "xray-windows.cfg", (HERE / "xray-windows.cfg").read_text())
    # LLVM names only MSVC and MinGW in the Windows branches of this file.
    locale = (llvm / "libcxx/src/locale.cpp").read_text()
    windows = "defined(_LIBCPP_MSVCRT) || defined(__MINGW32__)"
    expect(windows in locale, "locale.cpp has changed. See 'When you change the LLVM version' in README.md")
    write(build / "locale.cpp", locale.replace(windows, "defined(_LIBCPP_MSVCRT_LIKE)"))

    lines = [f"config = {SYSROOT / 'xray-windows.cfg'}",
             "rule cc\n  command = clang --config=$config -O2 -g -gcodeview -w $flags -MD -MF $out.d -c $in -o $out\n  depfile = $out.d\n  deps = gcc",
             "rule cxx\n  command = clang++ --config=$config -O2 -g -gcodeview -w $flags -MD -MF $out.d -c $in -o $out\n  depfile = $out.d\n  deps = gcc",
             "rule ar\n  command = rm -f $out && llvm-ar rcs $out $in",
             "rule implib\n  command = llvm-dlltool -m i386:x86-64 -d $in -l $out",
             f"rule res\n  command = cd {HERE} && llvm-rc /fo $out $in",
             f"build {SYSROOT}/lib/manifest.res: res {build}/manifest.rc | {HERE}/xray-windows.manifest"]
    write(build / "manifest.rc", '1 24 "xray-windows.manifest"\n')

    def library(name, sources, flags):
        objects = []
        for source in sources:
            objects.append(f"{name}/{source.name}.o")
            rule = "cxx" if source.suffix == ".cpp" else "cc"
            lines.append(f"build {objects[-1]}: {rule} {source}\n  flags = {flags}{' -std=c++26' if rule == 'cxx' else ''}")
        lines.append(f"build {SYSROOT}/lib/lib{name}.a: ar {' '.join(objects)}")

    builtins, unwind, abi, libcxx = llvm / "compiler-rt/lib/builtins", llvm / "libunwind", llvm / "libcxxabi", llvm / "libcxx/src"
    library("xwcrt", sorted((HERE / "sysroot/src").iterdir()), "-Wall -Wextra")
    library("builtins", [builtins / f"{name}.c" for name in BUILTINS] + [builtins / "cpu_model/x86.c"], f"-I{builtins}")
    library("unwind", [unwind / "src" / name for name in UNWIND],
            f"-I{unwind}/include -D_LIBUNWIND_IS_NATIVE_ONLY -D_LIBUNWIND_REMEMBER_HEAP_ALLOC -D_LIBUNWIND_DISABLE_VISIBILITY_ANNOTATIONS -fno-rtti -fms-extensions")
    building = f"-I{libcxx} -I{unwind}/include -D_LIBCPP_BUILDING_LIBRARY -DLIBCXX_BUILDING_LIBCXXABI"
    library("c++abi", [abi / "src" / f"{name}.cpp" for name in CXXABI], f"{building} -D_LIBCXXABI_BUILDING_LIBRARY")
    sources = [path for pattern in ("*.cpp", "filesystem/*.cpp", "ryu/*.cpp") for path in sorted(libcxx.glob(pattern))
               if path.name not in ("new.cpp", "locale.cpp")]
    sources += [libcxx / "support/win32" / name for name in ("locale_win32.cpp", "support.cpp", "thread_win32.cpp")]
    library("c++", sources + [build / "locale.cpp"], f"{building} -I{llvm}/libc -DLIBC_NAMESPACE=__llvm_libc_common_utils")
    for definition in sorted((HERE / "sysroot/def").glob("*.def")):
        lines.append(f"build {SYSROOT}/lib/lib{definition.stem}.a: implib {definition}")
    write(build / "build.ninja", "\n".join(lines) + "\n")
    run("ninja", "-C", build, f"-j{JOBS}", "--quiet")
    check_origins(compiled_files(build), "sysroot")
    print(f"sysroot ready: {SYSROOT}")


def compiled_files(build):
    """Return every file that Ninja's compile commands read, with its headers."""
    listing = run("ninja", "-C", build, "-t", "deps", capture_output=True, text=True).stdout
    return {build / line.strip() for line in listing.splitlines() if line.startswith("    ")}


def linked_files(archive):
    """Return the linker's input files, from the archive that LLD's --reproduce writes."""
    with tarfile.open(archive) as tar:
        paths = {pathlib.Path("/", *pathlib.Path(name).parts[1:]) for name in tar.getnames()}
    return {path for path in paths if path.name not in ("response.txt", "version.txt") and path.parent != pathlib.Path("/tmp")}


def check_origins(files, what):
    """Allow only Clang's own headers, the pinned LLVM sources, and files of this repository."""
    resources = run("clang", "-print-resource-dir", capture_output=True, text=True).stdout.strip()
    allowed = [pathlib.Path(resources).resolve(), OUT.resolve(), HERE]
    foreign = sorted(str(path) for path in {file.resolve() for file in files} if not any(path.is_relative_to(top) for top in allowed))
    expect(files and not foreign, f"{what} uses files of unknown origin:\n  " + "\n  ".join(foreign[:20]))


def rows(name):
    text = (HERE / "reference" / name).read_text()
    return [line.split("\t") for line in text.splitlines() if line and not line.startswith("#")]


def clang(source, *arguments, **options):
    compiler = "clang++" if source.suffix == ".cpp" else "clang"
    standard = ["-std=c++26"] if compiler == "clang++" else []
    return subprocess.run([compiler, f"--config={SYSROOT / 'xray-windows.cfg'}", *standard, *map(str, arguments), str(source)], **options)


def expect(condition, message):
    if not condition:
        sys.exit(f"FAILED: {message}")


def check_reference():
    """Compare the sysroot's headers and import libraries with the documented Windows API."""
    headers = "windows.h winsock2.h winioctl.h winerror.h errno.h io.h fcntl.h ntstatus.h".split()
    text = "".join(f"#include <{name}>\n" for name in headers)
    for name, value, header, _ in rows("constants.tsv"):
        text += f"#include <{header}>\n" if header not in headers and not header.startswith("_") else ""
        text += f'static_assert((unsigned)({name}) == {value}u, "{name}");\n'
    for kind, member, size in rows("layouts.tsv"):
        value = f"sizeof({kind})" if member == "sizeof" else f"offsetof({kind}, {member})"
        text += f'static_assert({value} == {size}, "{kind} {member}");\n'
    source = OUT / "tests/reference.cpp"
    write(source, text)
    expect(clang(source, "-fsyntax-only", "-Wno-everything").returncode == 0, "a constant or a structure differs from the Windows API")

    documented = {(dll, function) for dll, function, _, _ in rows("exports.tsv")}
    newest = max((int(version.rpartition(".")[2]) for _, _, version, _ in rows("exports.tsv") if version.startswith("10.0.")))
    expect(newest <= MINIMUM_BUILD, f"a function needs Windows build {newest}")
    for definition in (HERE / "sysroot/def").glob("*.def"):
        for function in definition.read_text().split()[3:]:
            expect((definition.stem + ".dll", function) in documented, f"{definition.name}: {function} is not in exports.tsv")

    # UCRT cannot free() an aligned block. Libraries that pair these functions with free() must not compile.
    for function in ("aligned_alloc(64, 64)", "posix_memalign(0, 64, 64)", "memalign(64, 64)"):
        source = OUT / "tests/forbidden.cpp"
        write(source, f"#include <stdlib.h>\n#include <malloc.h>\nvoid* block = (void*){function};\n")
        expect(clang(source, "-fsyntax-only", capture_output=True).returncode != 0, f"{function} must not exist")
    print("reference checks passed")


def imports(program):
    """Return the imported (dll, function) pairs of a program."""
    result, dll = set(), ""
    for line in run("llvm-readobj", "--coff-imports", program, capture_output=True, text=True).stdout.splitlines():
        key, _, value = line.strip().partition(": ")
        if key == "Name":
            dll = value.lower()
        elif key == "Symbol":
            result.add((dll, value.split(" ")[0]))
    return result


def check_program(program):
    """Check the imports and the unwind data of a finished program. It needs its link map beside it."""
    documented = {(dll, function) for dll, function, _, _ in rows("exports.tsv")}
    system = {dll for dll, _ in documented}
    for dll, function in imports(program):
        expect(dll in OUR_DLLS or (dll, function) in documented, f"{program.name} imports {function} from {dll}")
        expect(dll in system or dll in OUR_DLLS, f"{program.name} needs {dll}")

    # A function that moves the stack pointer without an unwind entry breaks exceptions and crash handlers.
    # Wine tolerates it.
    text = run("llvm-readobj", "--file-headers", "--unwind", program, capture_output=True, text=True).stdout
    base = int(re.search(r"ImageBase: 0x([0-9A-F]+)", text)[1], 16)
    entries = sorted((int(a, 16), int(b, 16)) for a, b in
                     re.findall(r"StartAddress: .*?\(?0x([0-9A-F]+)\)?\n\s+EndAddress: .*?\(?0x([0-9A-F]+)\)?", text))
    starts = [start for start, _ in entries]
    missing = {}
    for line in open(program.with_suffix(".map"), errors="replace"):
        # address, size, alignment, then the symbol after the section and file columns
        if match := re.match(r"([0-9a-f]+) [0-9a-f]+ +\d+ {17}(\S.*)$", line):
            address = base + int(match[1], 16)
            index = bisect.bisect_right(starts, address) - 1
            if index < 0 or address >= entries[index][1]:
                missing[address] = match[2]
    function = None
    process = subprocess.Popen(["llvm-objdump", "-d", "-j", ".text", "--no-show-raw-insn", str(program)], stdout=subprocess.PIPE, text=True, errors="replace")
    for line in process.stdout:
        if match := re.match(r"\s*([0-9a-f]+):\s+(\S+)\s*(.*)$", line):
            function = missing.get(int(match[1], 16), function)
            if function and (match[2].startswith("push") or (match[2].startswith("sub") and match[3].rstrip().endswith("%rsp"))):
                sys.exit(f"FAILED: {program.name}: {function} has no unwind entry")
            if match[2].startswith(("ret", "jmp", "int", "ud2")):
                function = None
    expect(process.wait() == 0 and entries, f"{program.name}: cannot read the unwind data")


def test():
    check_reference()
    tests = OUT / "tests"
    checker = tests / "allocation_check.o"
    expect(clang(HERE / "tests/support/allocation_check.c", "-O1", "-Wall", "-c", "-o", checker).returncode == 0, "allocation_check.c does not compile")
    programs = {}
    for source in sorted((HERE / "tests").glob("*.c*")):
        program = programs[source.stem] = tests / f"{source.stem}.exe"
        result = clang(source, "-O1", "-g", "-gcodeview", "-Wall", "-Werror", "-MD", "-MF", program.with_suffix(".d"), "-Wl,--pdb=", f"-Wl,--reproduce={program.with_suffix('.tar')}",
                       f"-Wl,-Map={program.with_suffix('.map')}", checker, "-o", program)
        expect(result.returncode == 0, f"{source.name} does not compile")
        headers = program.with_suffix(".d").read_text().replace("\\\n", " ").split()[1:]
        check_origins({pathlib.Path(name) for name in headers} | linked_files(program.with_suffix(".tar")), source.name)
        check_program(program)
    # Without UTF-8 in its manifest, a program sees what Windows before 1903 shows.
    programs["old_windows"] = tests / "old_windows.exe"
    manifest = (HERE / "xray-windows.manifest").read_bytes()
    program, old = programs["exit_order"].read_bytes(), manifest.replace(b">UTF-8<", b">en-US<")
    expect(program.count(manifest) == 1 and old != manifest, "the program does not contain the manifest")
    programs["old_windows"].write_bytes(program.replace(manifest, old))
    print("programs built; origins, imports and unwind data checked")

    abort = {3, 0xC0000409 & 0xFF}
    uncaught = "uncaught exception of type std::runtime_error: boom"
    cases = [
        ("c_runtime", ["argument one"], {0}, "passed"),
        ("cxx_runtime", [], {0}, "failures=0"),
        ("paths", [], {0}, "failures=0"),
        ("exit_output", [], {0}, "text without a line feed or a flush"),
        ("exit_order", [], {0}, "thread_local static"),
        ("semaphore", [], {0}, "changed=0"),
        ("old_windows", [], {1}, "needs Windows 10 version 1903"),
        ("allocator_pairing", [], {0}, ""),
        ("allocator_pairing", ["free-aligned"], {99}, "free() of an aligned block"),
        ("allocator_pairing", ["aligned-free-ordinary"], {99}, "_aligned_free() of an ordinary block"),
        ("crash", ["access"], {0xC0000005 & 0xFF}, "handler signal=11 address=0000000000000010"),
        # Wine has its own exit codes for a stack overflow.
        ("crash", ["stack"], range(256), "handler signal=11"),
        ("crash", ["stack-thread"], range(256), "handler signal=11"),
        ("crash", ["signal"], {8}, "signal() handler 11"),
        ("crash", ["signal-thread"], {8}, "signal() handler 11"),
        ("crash", ["throw"], abort, uncaught),
        ("crash", ["throw-thread"], abort, uncaught),
        ("crash", ["noexcept"], abort, uncaught),
        ("crash", ["abort"], abort, "handler signal=22"),
        ("crash", ["terminate-handler"], {7}, "terminate handler ran"),
    ]
    failures = 0
    wine_prefix()
    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        results = list(pool.map(lambda case: wine(programs[case[0]], *case[1]), cases))
    for (name, arguments, codes, text), (code, output) in zip(cases, results):
        passed = code in codes and text in output and "\r" not in output
        failures += not passed
        print(f"{'passed' if passed else 'FAILED'}  {name} {' '.join(arguments)}" + ("" if passed else f"\n  exit code {code}\n{output}"))
    expect(not failures, f"{failures} tests failed under Wine")


WINE_PREFIX = OUT / "wine"
WINE_ENVIRONMENT = {**os.environ, "WINEPREFIX": str(WINE_PREFIX), "WINEDEBUG": "-all", "WINEDLLOVERRIDES": "winedbg.exe=d;mscoree=;mshtml="}


def wine_prefix():
    if not shutil.which("wine"):
        sys.exit("Wine is missing. Install it, or use --container.")
    if not WINE_PREFIX.exists():
        run("wineboot", "-i", env=WINE_ENVIRONMENT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def wine(program, *arguments, timeout=60):
    """Run a program under Wine. Return its exit code, of which Wine keeps 8 bits, and its output."""
    folder = OUT / "tests/run"
    folder.mkdir(parents=True, exist_ok=True)
    try:
        result = subprocess.run(["wine", program, *arguments], env=WINE_ENVIRONMENT, cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
        return result.returncode, result.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as error:
        return "timeout", (error.stdout or b"").decode("utf-8", "replace")


COMMANDS = {"sysroot": build_sysroot, "test": test}


def in_container(arguments):
    engine = shutil.which("podman") or shutil.which("docker")
    if not engine:
        sys.exit("--container needs podman or docker.")
    CACHE.mkdir(parents=True, exist_ok=True)
    tag = "xray-windows:" + hashlib.sha256((HERE / "Containerfile").read_bytes()).hexdigest()[:12]
    if subprocess.run([engine, "image", "inspect", tag], capture_output=True).returncode:
        run(engine, "build", "-t", tag, "-f", HERE / "Containerfile", HERE)
    user = ["--userns=keep-id"] if engine.endswith("podman") else ["--user", f"{os.getuid()}:{os.getgid()}"]
    run(engine, "run", "--rm", *user, "-v", f"{REPO}:{REPO}", "-v", f"{CACHE}:{CACHE}", "-e", f"XRAY_DOWNLOAD_CACHE={CACHE}",
        "-e", "HOME=/tmp", "-w", REPO, tag, HERE / "build.py", *arguments)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--container", action="store_true", help="run in the pinned container")
    parser.add_argument("commands", nargs="*", metavar="command", help=", ".join(COMMANDS))
    options = parser.parse_args()
    if unknown := set(options.commands) - set(COMMANDS):
        parser.error(f"unknown command: {', '.join(sorted(unknown))}")
    if options.container:
        return in_container(options.commands)
    for name in options.commands or ["sysroot"]:
        COMMANDS[name]()


if __name__ == "__main__":
    main()
