#!/usr/bin/env python3
"""Cross-compile Windows x64 programs on Linux with Clang, LLD and LLVM sources.

No MinGW and no Microsoft SDK, CRT or Visual Studio file is used. See README.md.

  build.py [--container] [sysroot] [engine] [test]

sysroot  download the pinned sources and build _build/windows/sysroot
engine   build AnomalyR5.exe with the CMake preset windows-r5-vulkan
test     check the sysroot and run its tests under Wine, then the engine's tests
         if the engine is there

Without a command, sysroot and engine run. --container does the same in the
pinned container.
"""
import argparse, bisect, concurrent.futures, hashlib, os, pathlib, re, shutil, struct, subprocess, sys, tarfile, urllib.request, zipfile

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

ENGINE_BUILD = REPO / "_build/cmake/windows-r5-vulkan"

LLVM_VERSION = "23.1.8"
SDL_VERSION = "3.4.22"
# name: (official URL, SHA-256)
DOWNLOADS = {
    "llvm": (f"https://github.com/llvm/llvm-project/releases/download/llvmorg-{LLVM_VERSION}/llvm-project-{LLVM_VERSION}.src.tar.xz",
             "3c29e3e3f31b01df916fabbbf3590bb1901e6e88f96daa1891f9722a33916433"),
    "sdl-headers": (f"https://www.libsdl.org/release/SDL3-{SDL_VERSION}.tar.gz",
                    "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427"),
    "sdl-dll": (f"https://www.libsdl.org/release/SDL3-{SDL_VERSION}-win32-x64.zip",
                "274a51d063f1e66dc4a529af80e52e5f9de382be3f045b84f0560d76b277f417"),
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


def unpack(name, target, parts):
    """Unpack the parts of a source archive below target, without the archive's top folder."""
    with tarfile.open(fetch(name)) as tar:
        def wanted(member, path):
            name = member.name.partition("/")[2]
            return tarfile.data_filter(member.replace(name=name), path) if name.startswith(parts) else None
        tar.extractall(target, filter=wanted)


def unpack_llvm():
    target = OUT / f"llvm-{LLVM_VERSION}"
    if not target.exists():
        partial = target.with_suffix(".part")
        shutil.rmtree(partial, ignore_errors=True)
        unpack("llvm", partial, LLVM_PARTS)
        partial.rename(target)
    return target


def unpack_sdl():
    """Unpack the official SDL release where cmake/XRaySDL.cmake expects it."""
    target, version = OUT / "sdl3", OUT / "sdl3/VERSION"
    if version.exists() and version.read_text() == SDL_VERSION and (target / "LICENSE.txt").exists():
        return
    shutil.rmtree(target, ignore_errors=True)
    unpack("sdl-headers", target, "include/")
    with zipfile.ZipFile(fetch("sdl-dll")) as archive:
        for name in ("SDL3.dll", "LICENSE.txt"):
            archive.extract(name, target)
    version.write_text(SDL_VERSION)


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
    library("xwcrt", sorted((HERE / "sysroot/src").iterdir()), "-Wall -Wextra -fno-builtin")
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


# Files of Microsoft's SDKs in this repository, for the Visual Studio build.
MICROSOFT = ("sdk/libraries", "sdk/include/dxsdk", "sdk/include/DPlay")


def linked_files(archive):
    """Return the linker's input files, from the archive that LLD's --reproduce writes."""
    with tarfile.open(archive) as tar:
        paths = {pathlib.Path("/", *pathlib.Path(name).parts[1:]) for name in tar.getnames()}
    return {path for path in paths if path.name not in ("response.txt", "version.txt") and path.parent != pathlib.Path("/tmp")}


def check_origins(files, what, others=()):
    """Allow only Clang's own headers, files that this script made or unpacked, and the other folders."""
    resources = run("clang", "-print-resource-dir", capture_output=True, text=True).stdout.strip()
    allowed = [pathlib.Path(resources).resolve(), OUT.resolve(), HERE, *others]
    foreign = sorted(str(path) for path in {file.resolve() for file in files}
                     if not any(path.is_relative_to(top) for top in allowed) or any(path.is_relative_to(REPO / top) for top in MICROSOFT))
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
    headers = "windows.h psapi.h winsock2.h winioctl.h winerror.h errno.h io.h fcntl.h ntstatus.h".split()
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

    # libc++ uses __builtin_ldexpf and others. Clang makes them calls that do not see an inline function in math.h.
    declared = set(re.findall(r"(\w+)\([^()]*\)(?:;| {)", (SYSROOT / "include/math.h").read_text()))
    symbols = subprocess.run(["llvm-nm", "--defined-only", "--format=just-symbols", "--quiet", *(SYSROOT / "lib").iterdir()], check=True, capture_output=True, text=True).stdout
    missing = declared - set(symbols.split())
    expect("ldexpf" in declared and not missing, f"math.h has functions that are in no library: {' '.join(sorted(missing))}")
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
    base, entries = unwind_entries(program)
    expect(entries, f"{program.name} has no unwind data")
    starts = [start for start, _ in entries]
    disassembly = subprocess.Popen(["llvm-objdump", "-d", "-j", ".text", "--no-show-raw-insn", program], stdout=subprocess.PIPE)
    pushes = subprocess.run(["grep", "-E", r"\s(push|sub.*, %rsp$)"], stdin=disassembly.stdout, capture_output=True, text=True)
    expect(disassembly.wait() == 0, f"{program.name}: cannot disassemble it")
    for line in pushes.stdout.splitlines():
        address = int(line.partition(":")[0], 16) - base
        index = bisect.bisect_right(starts, address) - 1
        if index < 0 or address >= entries[index][1]:
            sys.exit(f"FAILED: {program.name}: {symbol_at(program, address)} has no unwind entry")


def unwind_entries(program):
    """Return the image base and the sorted (start, end) addresses in the .pdata section."""
    image = program.read_bytes()
    header = struct.unpack_from("<I", image, 0x3C)[0]
    sections, optional_size = struct.unpack_from("<H", image, header + 6)[0], struct.unpack_from("<H", image, header + 20)[0]
    base = struct.unpack_from("<Q", image, header + 24 + 24)[0]
    for index in range(sections):
        name, size, _, _, offset = struct.unpack_from("<8sIIII", image, header + 24 + optional_size + 40 * index)
        if name.rstrip(b"\0") == b".pdata":
            return base, sorted((start, end) for start, end, _ in struct.iter_unpack("<III", image[offset:offset + size // 12 * 12]) if start)
    return base, []


def symbol_at(program, address):
    """Return the last symbol before an address, from the program's link map."""
    found = (0, "?")
    for line in open(program.with_suffix(".map"), errors="replace"):
        if match := re.match(r"([0-9a-f]+) [0-9a-f]+ +\d+ {17}(\S.*)$", line):
            if found[0] <= int(match[1], 16) <= address:
                found = (int(match[1], 16), match[2])
    return found[1]


def test():
    check_reference()
    tests = OUT / "tests"
    checker = tests / "allocation_check.o"
    expect(clang(HERE / "tests/support/allocation_check.c", "-O1", "-Wall", "-c", "-o", checker).returncode == 0, "allocation_check.c does not compile")
    expect(clang(HERE / "tests/support/module_exports.cppm", "-std=c++26", "--precompile", "-o", tests / "module_exports.pcm").returncode == 0,
           "a C++ module cannot export the functions of our C headers")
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
        ("math", [], {0}, "failures=0"),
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
    if (ENGINE_BUILD / "CTestTestfile.cmake").exists():
        run("ctest", "--preset", "windows-r5-vulkan", "--parallel", JOBS, "--timeout", 120, cwd=REPO)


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


def build_engine():
    unpack_sdl()
    # A cold build is several times faster this way.
    run("cmake", "--preset", "windows-r5-vulkan", "-DXRAY_UNITY_BUILD=ON", cwd=REPO)
    run("cmake", "--build", ENGINE_BUILD, "--parallel", JOBS)
    program = REPO / "_build/_game/bin_dbg/AnomalyR5.exe"
    inputs = run("ninja", "-C", ENGINE_BUILD, "-t", "inputs", program, capture_output=True, text=True).stdout.splitlines()[1:]
    check_origins(compiled_files(ENGINE_BUILD) | {ENGINE_BUILD / name for name in inputs if (ENGINE_BUILD / name).is_file()}, program.name, [REPO])
    check_program(program)
    run(sys.executable, REPO / "tools/collect_licenses.py", program.parent / "licenses", "windows")
    print(f"engine ready: {program}")


COMMANDS = {"sysroot": build_sysroot, "engine": build_engine, "test": test}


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
    for name in options.commands or ["sysroot", "engine"]:
        COMMANDS[name]()


if __name__ == "__main__":
    main()
