#!/usr/bin/env python3
"""Copy ffmpeg/ffprobe and their Homebrew dylib closure into an app bundle.

Rewrites every non-system dependency to an @executable_path or @loader_path
reference so the app runs without Homebrew on the target Mac.
"""

import os
import shutil
import subprocess
import sys


def otool_deps(path):
    result = subprocess.run(
        ["otool", "-L", path], check=True, capture_output=True, text=True
    )
    deps = []
    for line in result.stdout.splitlines()[1:]:
        deps.append(line.strip().split(" (")[0])
    return deps


def is_system_dep(dep):
    return (
        dep.startswith("/System/")
        or dep.startswith("/usr/lib/")
        or dep.startswith("@executable_path/")
        or dep.startswith("@loader_path/")
        or dep.startswith("@rpath/")
    )


def is_third_party(dep):
    if is_system_dep(dep):
        return False
    return (
        dep.startswith("/opt/homebrew")
        or dep.startswith("/usr/local")
        or dep.startswith("/opt/local")
    )


def run_tool(args):
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        raise SystemExit(
            "%s failed:\n%s%s" % (
                " ".join(args), result.stdout, result.stderr
            )
        )


def collect_closure(ffmpeg_real, ffprobe_real):
    """Return {real_library_path: copied_basename}."""
    libraries = {}
    pending = [ffmpeg_real, ffprobe_real]
    while pending:
        path = pending.pop()
        real = os.path.realpath(path)
        for dep in otool_deps(real):
            if not is_third_party(dep):
                continue
            dep_real = os.path.realpath(dep)
            if dep_real not in libraries:
                # Keep the soname-style basename used in dependency lists
                # (for example libavcodec.63.dylib).
                libraries[dep_real] = os.path.basename(dep)
                pending.append(dep_real)
    return libraries


def rewrite(path, libraries, prefix):
    for dep in otool_deps(path):
        if not is_third_party(dep):
            continue
        dep_real = os.path.realpath(dep)
        if dep_real not in libraries:
            raise SystemExit("dependency missing from bundle: %s" % dep)
        replacement = prefix + libraries[dep_real]
        if dep != replacement:
            run_tool(["install_name_tool", "-change", dep, replacement, path])


def main():
    if len(sys.argv) != 3:
        print("usage: bundle_ffmpeg.py <Resources dir> <ffmpeg path>", file=sys.stderr)
        return 2
    resources = sys.argv[1]
    ffmpeg_path = sys.argv[2]
    ffprobe_path = os.path.join(os.path.dirname(ffmpeg_path), "ffprobe")
    if not os.path.exists(ffprobe_path):
        found = shutil.which("ffprobe")
        if not found:
            raise SystemExit("ffprobe not found next to ffmpeg or on PATH")
        ffprobe_path = found

    ffmpeg_real = os.path.realpath(ffmpeg_path)
    ffprobe_real = os.path.realpath(ffprobe_path)
    libraries = collect_closure(ffmpeg_real, ffprobe_real)

    bin_dir = os.path.join(resources, "bin")
    lib_dir = os.path.join(resources, "lib")
    os.makedirs(bin_dir, exist_ok=True)
    os.makedirs(lib_dir, exist_ok=True)
    # Start from a clean copy so stale dylibs from an older ffmpeg do not linger.
    for directory in (bin_dir, lib_dir):
        for entry in os.listdir(directory):
            full = os.path.join(directory, entry)
            if os.path.isfile(full):
                os.unlink(full)

    shutil.copy2(ffmpeg_real, os.path.join(bin_dir, "ffmpeg"))
    shutil.copy2(ffprobe_real, os.path.join(bin_dir, "ffprobe"))
    for real, base in sorted(libraries.items(), key=lambda item: item[1]):
        shutil.copy2(real, os.path.join(lib_dir, base))

    for base in sorted(libraries.values()):
        target = os.path.join(lib_dir, base)
        rewrite(target, libraries, "@loader_path/")
        run_tool(["install_name_tool", "-id", "@loader_path/" + base, target])
        run_tool(["codesign", "--force", "--sign", "-", target])

    for name in ("ffmpeg", "ffprobe"):
        target = os.path.join(bin_dir, name)
        rewrite(target, libraries, "@executable_path/../lib/")
        run_tool(["codesign", "--force", "--sign", "-", target])

    # Verify no build-machine absolute dependency survived.
    for directory in (bin_dir, lib_dir):
        for name in sorted(os.listdir(directory)):
            path = os.path.join(directory, name)
            for dep in otool_deps(path):
                if is_third_party(dep):
                    raise SystemExit(
                        "unrewritten dependency %s in %s" % (dep, path)
                    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
