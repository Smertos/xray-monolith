#!/usr/bin/env python3
"""Compiler launcher that caches C++ module units, which ccache refuses.

Usage: module_cache.py <compiler> <arguments>, set by XRAY_MODULE_CACHE.

ccache handles the files that import modules but not the units that define them
("Unsupported source language"). For those this keeps the compiled module, the
object and the dependency file under XR_MODULE_CACHE_DIR (default
~/.cache/xr-module-cache). A stored result is used again when the compiler, the
command, the source, every included file and every imported module are the same
by content. Like ccache's direct mode it trusts the list of included files of
the earlier compilation. Only for Clang: it reads the module map CMake writes.
"""
import hashlib
import json
import os
import re
import sys
import time

VERSION = '1'


def file_digest(path):
    with open(path, 'rb') as stream:
        return hashlib.file_digest(stream, 'blake2b').hexdigest()[:40]


def module_digest(path):
    """Content digest of a compiled module, kept beside it until it changes."""
    stat = os.stat(path)
    stamp = f'{stat.st_size} {stat.st_mtime_ns} '
    try:
        with open(path + '.digest') as stream:
            text = stream.read()
        if text.startswith(stamp):
            return text[len(stamp):]
    except OSError:
        pass
    digest = file_digest(path)
    write(path + '.digest', stamp + digest)
    return digest


def write(path, text):
    temporary = f'{path}.{os.getpid()}'
    with open(temporary, 'w') as stream:
        stream.write(text)
    os.replace(temporary, path)


def copy(source, target):
    temporary = f'{target}.{os.getpid()}'
    with open(source, 'rb') as stream, open(temporary, 'wb') as out:
        out.write(stream.read())
    os.replace(temporary, target)


def included_files(path):
    text = open(path).read().replace('\\\n', ' ').split(': ', 1)[1]
    return [re.sub(r'\\(.)', r'\1', name) for name in re.findall(r'(?:\\.|[^\s\\])+', text)]


def main():
    command = sys.argv[1:]
    after = {previous: argument for previous, argument in zip(command, command[1:])}
    module_map = next((a[1:] for a in command if a.startswith('@') and a.endswith('.modmap')), None)
    outputs = [after.get('-o'), after.get('-MF')]
    if not module_map or not all(outputs):
        os.execvp(command[0], command)
    text = open(module_map).read()
    module = re.search(r'^-fmodule-output="?([^"\n]+)', text, re.M)
    if module:
        outputs.append(module[1])
    elif '--precompile' not in command:
        os.execvp(command[0], command)

    compiler = os.path.realpath(command[0])  # CMake gives the full path
    stat = os.stat(compiler)
    key = hashlib.blake2b(json.dumps([
        VERSION, compiler, stat.st_size, stat.st_mtime_ns, os.getcwd(), command, text,
        [module_digest(path) for path in re.findall(r'^-fmodule-file="?[^="\n]+=([^"\n]+)', text, re.M)],
    ]).encode()).hexdigest()[:40]
    folder = os.path.join(os.environ.get('XR_MODULE_CACHE_DIR') or os.path.expanduser('~/.cache/xr-module-cache'),
                          key[:2])
    manifest = os.path.join(folder, key + '.json')
    try:
        with open(manifest) as stream:
            results = json.load(stream)
    except (OSError, ValueError):
        results = []
    digests = {}

    def unchanged(path, digest):
        if path not in digests:
            try:
                digests[path] = file_digest(path)
            except OSError:
                digests[path] = None
        return digests[path] == digest

    for result in results:
        if all(unchanged(path, digest) for path, digest in result['files'].items()):
            try:
                for number, output in enumerate(outputs):
                    copy(os.path.join(folder, f'{result["name"]}.{number}'), output)
            except OSError:
                break
            compiled = outputs[-1] if module else outputs[0]
            stat = os.stat(compiled)
            write(compiled + '.digest', f'{stat.st_size} {stat.st_mtime_ns} {result["module"]}')
            sys.stderr.write(result['messages'])
            return 0

    import subprocess  # slow to load, and a hit does not need it
    start = time.time_ns()
    run = subprocess.run(command, stderr=subprocess.PIPE, text=True)
    sys.stderr.write(run.stderr)
    if run.returncode:
        return run.returncode
    included = included_files(outputs[1])
    if any(os.stat(path).st_mtime_ns >= start for path in included):
        return 0  # edited while it compiled
    files = {path: file_digest(path) for path in included}
    name = hashlib.blake2b(json.dumps([key, files]).encode()).hexdigest()[:40]
    os.makedirs(folder, exist_ok=True)
    for number, output in enumerate(outputs):
        copy(output, os.path.join(folder, f'{name}.{number}'))
    result = {'name': name, 'files': files, 'messages': run.stderr,
              'module': module_digest(outputs[-1] if module else outputs[0])}
    write(manifest, json.dumps([result] + results[:7]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
